// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ScreenAudio.h"
#include "ScreenAudioCapture.h"
#include "ClientUser.h"
#include "Global.h"
#include "ServerHandler.h"

#include <QAudioSink>
#include <QCoreApplication>
#include <QMediaDevices>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QWidgetAction>
#include <QWindowCapture>
#include <QScreenCapture>

namespace {
QString soundText(const char *text) {
	return QCoreApplication::translate("ScreenAudio", text);
}
} // namespace

struct ScreenAudioSender::State {
	QAction *toggle;
	QPointer< QObject > preview;
	QTimer timer;
	std::unique_ptr< ScreenAudio::Capture > capture;
	std::unique_ptr< ScreenAudio::Encoder > encoder;
	std::uint64_t target = 0;
	std::uint64_t number = 0;
	unsigned int id = 0;
	unsigned int listeners = 0;

	void reset() {
		timer.stop();
		capture.reset();
		encoder.reset();
	}
	void tick() {
		if (capture->failed) {
			toggle->setChecked(false);
			toggle->setText(soundText("Sound unavailable · Retry"));
			return;
		}
		ScreenAudio::Frame frame;
		if (!capture->read(frame) || !listeners)
			return;
		auto server = Global::get().sh;
		if (server && server->screenAudioEnabled)
			server->sendScreenAudio(id, number++, encoder->encode(frame));
	}
};

ScreenAudioSender::ScreenAudioSender(QMenu *sharing, QMenu *video)
	: QObject(video), m_state(std::make_unique< State >()) {
	auto &s = *m_state;
	s.toggle = sharing->addAction(soundText("Share sound"));
	s.toggle->setObjectName(QStringLiteral("shareSoundAction"));
	s.toggle->setVisible(false);
	s.toggle->setCheckable(true);
	video->addAction(s.toggle);
	s.timer.setTimerType(Qt::PreciseTimer);
	connect(&s.timer, &QTimer::timeout, this, [this]() { m_state->tick(); });
	connect(s.toggle, &QAction::toggled, this, [this](bool enabled) {
		auto &state = *m_state;
		state.reset();
		state.toggle->setText(state.target ? soundText("Share application sound")
										   : soundText("Share desktop sound except Mumble"));
		if (!enabled || !state.id)
			return;
		// A window can close or change owner while the sound menu is open.
		if (state.preview && ScreenAudio::target(state.preview) == state.target)
			state.capture = ScreenAudio::start(state.target);
		if (!state.capture) {
			state.toggle->setChecked(false);
			state.toggle->setText(soundText("Sound unavailable · Retry"));
			return;
		}
		state.encoder = std::make_unique< ScreenAudio::Encoder >();
		state.timer.start(20);
	});
}

ScreenAudioSender::~ScreenAudioSender() = default;

void ScreenAudioSender::published(unsigned int stream, QObject *preview) {
	stop();
	const auto target = ScreenAudio::target(preview);
	if (!target)
		return;
	auto &s = *m_state;
	s.id = stream;
	s.preview = preview;
	s.target = *target;
	s.toggle->setText(s.target ? soundText("Share application sound") : soundText("Share desktop sound except Mumble"));
	s.toggle->setVisible(true);
}

void ScreenAudioSender::viewers(unsigned int stream, unsigned int count) {
	if (m_state->id == stream)
		m_state->listeners = count;
}

void ScreenAudioSender::stop(unsigned int stream) {
	auto &s = *m_state;
	if (stream && stream != s.id)
		return;
	s.toggle->setChecked(false);
	s.toggle->setVisible(false);
	s.reset();
	s.preview.clear();
	s.listeners = s.id = 0;
	s.number = 0;
}

namespace {
class Receiver : public QObject {
	ScreenAudio::Decoder decoder;
	QAudioSink *sink = nullptr;
	QIODevice *device = nullptr;
	QToolButton *button;
	QAction *mute;
	QSlider *volume;
	unsigned int stream;
	unsigned int owner;
	QIcon normal;
	QIcon muted;

	void adjust() {
		const bool silent = mute->isChecked() || !volume->value();
		button->setIcon(silent ? muted : normal);
		button->setToolTip(silent ? soundText("Stream muted") : soundText("Stream volume"));
		if (sink)
			sink->setVolume(silent ? 0.0f : static_cast< float >(volume->value()) / 100.0f);
	}

	void play() {
		const auto server = Global::get().sh;
		if (!server || !server->screenAudioEnabled)
			return;
		const auto packet = server->takeScreenAudio(stream);
		auto *speaker = ClientUser::get(owner);
		auto *self = ClientUser::get(Global::get().uiSession);
		if (!speaker || !self || self->cChannel != speaker->cChannel || speaker->bLocalMute
			|| self->bSelfDeaf || self->bDeaf || Global::get().s.bDeaf) {
			if (sink) {
				sink->reset();
				delete sink;
				sink = nullptr;
				device = nullptr;
			}
			return;
		}
		ScreenAudio::Frame samples;
		if (!decoder.decode(packet, samples))
			return;
		button->show();
		if (!sink) {
			QAudioFormat format;
			format.setSampleRate(ScreenAudio::Rate);
			format.setChannelCount(ScreenAudio::Channels);
			format.setSampleFormat(QAudioFormat::Int16);
			sink = new QAudioSink(QMediaDevices::defaultAudioOutput(), format, this);
			sink->setBufferSize(ScreenAudio::Bytes * 4);
			adjust();
			device = sink->start();
			if (!device)
				button->setToolTip(soundText("Audio output unavailable"));
		}
		if (device && sink->bytesFree() >= ScreenAudio::Bytes)
			device->write(reinterpret_cast< const char * >(samples.data()), ScreenAudio::Bytes);
	}

public:
	Receiver(QToolButton *control, unsigned int id, unsigned int session)
		: QObject(control), button(control), stream(id), owner(session), normal(control->icon()) {
		auto image = normal.pixmap(32, 32);
		QPainter painter(&image);
		painter.setPen(QPen(Qt::red, 3));
		painter.drawLine(3, 29, 29, 3);
		painter.end();
		muted = QIcon(image);
		auto *menu = new QMenu(button);
		mute = menu->addAction(soundText("Mute stream"));
		mute->setCheckable(true);
		auto *row = new QWidgetAction(menu);
		volume = new QSlider(Qt::Horizontal, menu);
		volume->setObjectName(QStringLiteral("streamVolume"));
		volume->setAccessibleName(soundText("Stream volume"));
		volume->setRange(0, 100);
		volume->setValue(70);
		volume->setMinimumWidth(150);
		row->setDefaultWidget(volume);
		menu->addAction(row);
		connect(button, &QToolButton::clicked, menu, [menu, control]() {
			menu->popup(control->mapToGlobal(QPoint(0, control->height())));
		});
		connect(volume, &QSlider::valueChanged, this, [this]() { adjust(); });
		connect(mute, &QAction::toggled, this, [this]() { adjust(); });
		auto *timer = new QTimer(this);
		timer->setTimerType(Qt::PreciseTimer);
		connect(timer, &QTimer::timeout, this, [this]() { play(); });
		timer->start(20);
	}
	~Receiver() override {
		if (sink)
			sink->reset();
	}
};
} // namespace

void attachScreenAudio(QToolButton *button, unsigned int stream, unsigned int owner) {
	if (button)
		new Receiver(button, stream, owner);
}
