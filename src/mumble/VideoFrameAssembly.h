// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "VideoLimits.h"

#include <QByteArray>
#include <QList>
#include <QMap>

#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>

// One assembly per subscribed stream. The owner resets it when the stream ends
// and supplies a monotonically increasing frame number within that stream.
class VideoFrameAssembly {
public:
	using Clock = std::chrono::steady_clock;
	static constexpr auto MaxAge = std::chrono::milliseconds(500);
	static constexpr int FragmentBytes = VideoLimits::FragmentBytes;
	static constexpr int MaxFragments = VideoLimits::MaxFragments;

	std::optional< QByteArray > add(std::uint64_t frame, int index, int count, QByteArray payload, Clock::time_point now = Clock::now(), bool keyframe = false) {
		if (count < 1 || count > MaxFragments || index < 0 || index >= count || payload.isEmpty()
			|| payload.size() > FragmentBytes || (index < count - 1 && payload.size() != FragmentBytes))
			return std::nullopt;

		if (!m_frame || frame > *m_frame) {
			m_frame = frame;
			m_keyframe = keyframe;
			m_deadline = now + MaxAge;
			m_fragments = QList< QByteArray >(count);
			m_received = 0;
		}
		if (frame == *m_frame && keyframe != m_keyframe)
			discardIncomplete();
		if (now >= m_deadline)
			return std::nullopt;
		if (frame != *m_frame || m_fragments.size() != count || !m_fragments[index].isEmpty())
			return std::nullopt;

		m_fragments[index] = std::move(payload);
		if (++m_received != count)
			return std::nullopt;

		QByteArray encoded;
		encoded.reserve((count - 1) * FragmentBytes + m_fragments.last().size());
		for (const auto &fragment : m_fragments)
			encoded.append(fragment);
		discardIncomplete();
		return encoded;
	}

	bool expiredIncomplete(Clock::time_point now = Clock::now()) const {
		return !m_fragments.isEmpty() && now >= m_deadline;
	}

	Clock::time_point deadline() const { return m_deadline; }

	// Retain the sequence number so late fragments cannot restart this frame.
	void discardIncomplete() {
		m_fragments.clear();
		m_received = 0;
	}

private:
	Clock::time_point m_deadline{};
	bool m_keyframe = false;
	std::optional< std::uint64_t > m_frame;
	QList< QByteArray > m_fragments;
	int m_received = 0;
};

// A short reorder buffer for the independent Opus sequence. Never play a
// delayed backlog after the event loop or network has stalled.
class ScreenAudioQueue {
	using Clock = VideoFrameAssembly::Clock;
	struct Packet {
		QByteArray bytes;
		Clock::time_point arrival;
	};
	QMap< std::uint64_t, Packet > m_packets;
	std::optional< std::uint64_t > m_played;

public:
	void push(std::uint64_t number, QByteArray bytes, Clock::time_point now = Clock::now()) {
		if ((m_played && number <= *m_played) || m_packets.contains(number))
			return;
		m_packets.insert(number, Packet{ std::move(bytes), now });
		while (m_packets.size() > 6)
			m_packets.erase(m_packets.begin());
	}

	QByteArray take(Clock::time_point now = Clock::now()) {
		while (!m_packets.isEmpty()) {
			auto first = m_packets.begin();
			const auto age = now - first->arrival;
			if (m_packets.size() < 2 && age < std::chrono::milliseconds(20))
				return {};
			m_played = first.key();
			auto data = std::move(first->bytes);
			m_packets.erase(first);
			if (age < std::chrono::milliseconds(140))
				return data;
		}
		return {};
	}
};

class VideoRecovery {
public:
	using Clock = VideoFrameAssembly::Clock;

	bool shouldRequest(bool missing, Clock::time_point now = Clock::now()) {
		if (!missing) {
			if (!m_attempts && m_joining)
				m_next = {};
			m_joining = false;
			m_attempts = 0;
			return false;
		}
		if (now < m_next)
			return false;
		// Even a brief good frame between losses must not bypass the cooldown.
		if (m_attempts < 4)
			++m_attempts;
		m_next = now + std::chrono::seconds(stalled() ? 4 : 1);
		return true;
	}

	bool stalled() const { return m_attempts >= 4; }

private:
	bool m_joining = true;
	int m_attempts = 0;
	// Joining already requests a keyframe from the publisher.
	Clock::time_point m_next = Clock::now() + std::chrono::seconds(1);
};

// VP8 interframes require a new keyframe after a gap or backlog.
class VideoFrameQueue {
public:
	struct Frame {
		std::uint64_t number;
		bool keyframe;
		QByteArray data;
		VideoFrameAssembly::Clock::time_point deadline;

		bool validHeader(unsigned int width, unsigned int height) const {
			const auto bytes = std::span(reinterpret_cast< const std::uint8_t * >(data.constData()),
										 static_cast< std::size_t >(data.size()));
			return VideoLimits::validFrameHeader(bytes, keyframe, width, height);
		}
	};

	void push(std::uint64_t number, bool keyframe, QByteArray data,
			  VideoFrameAssembly::Clock::time_point deadline = VideoFrameAssembly::Clock::now() + VideoFrameAssembly::MaxAge) {
		if (keyframe || !m_last || number != *m_last + 1 || m_frames.size() >= 4) {
			m_frames.clear();
			m_last.reset();
			if (!keyframe)
				return;
		}
		m_last = number;
		m_frames.append(Frame{ number, keyframe, std::move(data), deadline });
	}

	std::optional< Frame > take(VideoFrameAssembly::Clock::time_point now = VideoFrameAssembly::Clock::now()) {
		if (m_frames.isEmpty())
			return std::nullopt;
		if (now >= m_frames.first().deadline) {
			m_frames.clear();
			m_last.reset();
			return std::nullopt;
		}
		return m_frames.takeFirst();
	}

	void discardDependentFrames() {
		// A queued keyframe already replaced all earlier dependencies.
		if (!m_frames.isEmpty() && m_frames.first().keyframe)
			return;
		m_frames.clear();
		m_last.reset();
	}

	bool needsKeyframe() const { return !m_last; }

private:
	QList< Frame > m_frames;
	std::optional< std::uint64_t > m_last;
};
