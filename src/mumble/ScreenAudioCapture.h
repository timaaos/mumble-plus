// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "ScreenAudioCodec.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <optional>

namespace ScreenAudio {
// All native callbacks push PCM into a bounded buffer. Never enqueue one
// GUI event per hardware callback or retain audio from a stopped capture.
class Buffer {
	std::mutex m_lock;
	QByteArray m_pcm;

public:
	void append(const void *data, std::size_t size) {
		if (!data || !size || size % 4)
			return;
		std::lock_guard guard(m_lock);
		const auto bytes = static_cast< qsizetype >(qMin< std::size_t >(size, Bytes * 3));
		m_pcm.append(static_cast< const char * >(data) + (size - static_cast< std::size_t >(bytes)), bytes);
		if (m_pcm.size() > Bytes * 3)
			m_pcm.remove(0, m_pcm.size() - Bytes * 3);
	}
	bool read(Frame &frame) {
		std::lock_guard guard(m_lock);
		if (m_pcm.size() < Bytes)
			return false;
		std::memcpy(frame.data(), m_pcm.constData(), Bytes);
		m_pcm.remove(0, Bytes);
		return true;
	}
};

struct Capture {
	std::atomic_bool failed{ false };
	virtual ~Capture() = default;
	virtual bool read(Frame &frame) = 0;
};

// Zero means the desktop, with this process excluded. An unresolved window
// must never be promoted to desktop capture.
std::optional< std::uint64_t > target(QObject *preview);
std::unique_ptr< Capture > start(std::uint64_t target);
} // namespace ScreenAudio
