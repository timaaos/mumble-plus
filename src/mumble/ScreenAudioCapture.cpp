// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ScreenAudioCapture.h"

#include <QGuiApplication>
#include <QScreenCapture>
#include <QWindowCapture>
#if __has_include(<QtMultimedia/private/qcapturablewindow_p.h>)
# include <QtMultimedia/private/qcapturablewindow_p.h>
# define HAS_WINDOW_ID
#endif

#ifdef USE_PULSEAUDIO
# include "PulseAudio.h"
# include <algorithm>
# include <map>
# if defined(HAS_WINDOW_ID) && QT_CONFIG(xcb)
#  include <X11/Xatom.h>
#  include <X11/Xlib.h>
# endif
#elif defined(Q_OS_WIN) && defined(_MSC_VER)
# include <windows.h>
#endif

namespace ScreenAudio {
std::optional< std::uint64_t > target(QObject *preview) {
#if defined(USE_PULSEAUDIO) || defined(Q_OS_MACOS) || (defined(Q_OS_WIN) && defined(_MSC_VER))
	const auto *screen = preview->findChild< QScreenCapture * >();
	if (screen && screen->isActive())
		return 0;
# ifdef HAS_WINDOW_ID
	const auto *capture = preview->findChild< QWindowCapture * >();
	if (!capture || !capture->isActive())
		return {};
	const auto window = capture->window();
	const auto *handle = QCapturableWindowPrivate::handle(window);
	if (!handle || !window.isValid())
		return {};
	std::uint64_t pid = 0;
#  if defined(Q_OS_WIN)
	DWORD owner = 0;
	GetWindowThreadProcessId(reinterpret_cast< HWND >(handle->id), &owner);
	pid = owner;
#  elif defined(Q_OS_MACOS)
	// ScreenCaptureKit resolves the window to its owning application.
	if (handle->id)
		return handle->id;
#  elif QT_CONFIG(xcb)
	auto *native = qGuiApp->nativeInterface< QNativeInterface::QX11Application >();
	if (!native)
		return {};
	auto *display = native->display();
	const Atom property = XInternAtom(display, "_NET_WM_PID", True);
	if (!property)
		return {};
	Atom type;
	int format;
	unsigned long count, left;
	unsigned char *data = nullptr;
	if (XGetWindowProperty(display, handle->id, property, 0, 1, False, XA_CARDINAL, &type, &format, &count,
						   &left, &data) == Success && data && type == XA_CARDINAL && format == 32 && count == 1)
		pid = *reinterpret_cast< unsigned long * >(data);
	if (data)
		XFree(data);
#  endif
	if (pid && pid != static_cast< std::uint64_t >(QCoreApplication::applicationPid()))
		return pid;
# endif
#else
	Q_UNUSED(preview);
#endif
	return {};
}

#ifdef USE_PULSEAUDIO
namespace {
class PulseCapture final : public Capture {
	struct Api : PulseAudio {
		decltype(&pa_stream_set_monitor_stream) selectInput =
			reinterpret_cast< decltype(&pa_stream_set_monitor_stream) >(m_lib.resolve("pa_stream_set_monitor_stream"));
	};
	Api api;
	pa_threaded_mainloop *loop = nullptr;
	pa_context *context = nullptr;
	bool running = false;
	const std::uint64_t pid;
	struct Track {
		PulseCapture *owner = nullptr;
		pa_stream *stream = nullptr;
		Buffer buffer;
	};
	std::map< uint32_t, QByteArray > monitors;
	std::map< uint32_t, Track > tracks;

	void release(pa_operation *op) {
		if (op)
			api.operation_unref(op);
		else
			failed = true;
	}

	void remove(uint32_t id) {
		auto entry = tracks.find(id);
		if (entry == tracks.end())
			return;
		auto *stream = entry->second.stream;
		if (stream) {
			api.stream_set_read_callback(stream, nullptr, nullptr);
			api.stream_set_state_callback(stream, nullptr, nullptr);
			api.stream_disconnect(stream);
			api.stream_unref(stream);
		}
		tracks.erase(entry);
	}

	static void samples(pa_stream *stream, size_t, void *userdata) {
		auto &track = *static_cast< Track * >(userdata);
		const void *pcm = nullptr;
		size_t bytes = 0;
		auto &pa = track.owner->api;
		if (pa.stream_peek(stream, &pcm, &bytes) < 0 || !bytes)
			return;
		if (pcm)
			track.buffer.append(pcm, bytes);
		pa.stream_drop(stream);
	}

	void add(const pa_sink_input_info &info) {
		if (tracks.contains(info.index) || tracks.size() >= 16 || !info.proplist || !monitors.contains(info.sink))
			return;
		const auto prop = [&](const char *key) { return QByteArray(api.proplist_gets(info.proplist, key)); };
		const auto owner = prop(PA_PROP_APPLICATION_PROCESS_ID).toULongLong();
		if (!owner || owner == static_cast< std::uint64_t >(QCoreApplication::applicationPid())
			|| (pid && owner != pid) || prop(PA_PROP_APPLICATION_PROCESS_BINARY).toLower().startsWith("mumble")
			|| prop(PA_PROP_APPLICATION_NAME).toLower().startsWith("mumble"))
			return;
		const pa_sample_spec format{ PA_SAMPLE_S16NE, Rate, Channels };
		auto &track = tracks[info.index];
		track.owner = this;
		track.stream = api.stream_new(context, "MumblePlus shared application", &format, nullptr);
		// Failure to select the exact sink input must never fall back to recording
		// the entire monitor, which would feed the voice call back to viewers.
		if (!track.stream || api.selectInput(track.stream, info.index) < 0) {
			remove(info.index);
			failed = true;
			return;
		}
		api.stream_set_read_callback(track.stream, samples, &track);
		api.stream_set_state_callback(track.stream, [](pa_stream *s, void *data) {
			auto *self = static_cast< PulseCapture * >(data);
			if (self->api.stream_get_state(s) == PA_STREAM_FAILED)
				self->failed = true;
		}, this);
		const pa_buffer_attr attr{ Bytes * 4, UINT32_MAX, UINT32_MAX, UINT32_MAX, Bytes };
		if (api.stream_connect_record(track.stream, monitors.at(info.sink).constData(), &attr, PA_STREAM_DONT_MOVE) < 0) {
			remove(info.index);
			failed = true;
		}
	}

	void scan() {
		release(api.context_get_sink_info_list(context, [](pa_context *, const pa_sink_info *sink, int end, void *data) {
			auto &self = *static_cast< PulseCapture * >(data);
			if (sink && sink->monitor_source_name && *sink->monitor_source_name)
				self.monitors[sink->index] = sink->monitor_source_name;
			if (end > 0)
				self.release(self.api.context_get_sink_input_info_list(self.context,
					[](pa_context *, const pa_sink_input_info *input, int, void *obj) {
						if (input)
							static_cast< PulseCapture * >(obj)->add(*input);
					}, &self));
		}, this));
	}

public:
	explicit PulseCapture(std::uint64_t targetPid) : pid(targetPid) {
		failed = true;
		if (!api.m_ok || !api.selectInput || !(loop = api.threaded_mainloop_new()))
			return;
		context = api.context_new_with_proplist(api.threaded_mainloop_get_api(loop), "MumblePlus sound", nullptr);
		if (!context)
			return;
		api.context_set_state_callback(context, [](pa_context *c, void *data) {
			auto &self = *static_cast< PulseCapture * >(data);
			const auto state = self.api.context_get_state(c);
			if (state == PA_CONTEXT_READY) {
				self.api.context_set_subscribe_callback(c, [](pa_context *, pa_subscription_event_type_t type,
															  uint32_t index, void *obj) {
					auto &capture = *static_cast< PulseCapture * >(obj);
					if ((type & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_REMOVE)
						capture.remove(index);
					else if ((type & PA_SUBSCRIPTION_EVENT_TYPE_MASK) == PA_SUBSCRIPTION_EVENT_NEW)
						capture.scan();
				}, &self);
				self.release(self.api.context_subscribe(c, PA_SUBSCRIPTION_MASK_SINK_INPUT, nullptr, nullptr));
				self.scan();
			} else if (state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED) {
				self.failed = true;
			}
		}, this);
		if (api.context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) < 0)
			return;
		failed = false;
		running = api.threaded_mainloop_start(loop) == 0;
		if (!running)
			failed = true;
	}

	~PulseCapture() override {
		if (running)
			api.threaded_mainloop_stop(loop);
		while (!tracks.empty())
			remove(tracks.begin()->first);
		if (context) {
			api.context_disconnect(context);
			api.context_unref(context);
		}
		if (loop)
			api.threaded_mainloop_free(loop);
	}

	bool read(Frame &frame) override {
		bool got = false;
		frame.fill(0);
		api.threaded_mainloop_lock(loop);
		for (auto &entry : tracks) {
			Frame next;
			if (!entry.second.buffer.read(next))
				continue;
			got = true;
			for (std::size_t i = 0; i < frame.size(); ++i)
				frame[i] = static_cast< opus_int16 >(std::clamp(frame[i] + next[i], -32768, 32767));
		}
		api.threaded_mainloop_unlock(loop);
		return got;
	}
};
} // namespace

std::unique_ptr< Capture > start(std::uint64_t pid) {
	return std::make_unique< PulseCapture >(pid);
}
#elif !defined(Q_OS_MACOS) && (!defined(Q_OS_WIN) || !defined(_MSC_VER))
std::unique_ptr< Capture > start(std::uint64_t) {
	return {};
}
#endif
} // namespace ScreenAudio
