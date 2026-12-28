// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "VideoLimits.h"

#include <QByteArray>
#include <QList>

#include <chrono>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

// Owned by the Murmur control thread. Caller supplies authenticated session IDs
// and current channel membership. Revoke a session before moving or releasing it.
class TcpVideoFrame {
public:
	using Clock = std::chrono::steady_clock;
	static constexpr int MaxBytes = VideoLimits::TcpBurstBytes;

	QByteArray add(std::uint64_t number, unsigned int index, unsigned int count, QByteArray packet,
				   std::uint64_t generation = 0, Clock::time_point now = Clock::now(), bool keyframe = false) {
		if (!count || count > 64 || index >= count || packet.isEmpty())
			return {};
		if (!m_number || number > *m_number) {
			m_number = number;
			m_keyframe = keyframe;
			m_generation = generation;
			m_deadline = now + std::chrono::milliseconds(500);
			m_packets = QList< QByteArray >(count);
			m_bytes = 0;
			m_received = 0;
		}
		if (number == *m_number && keyframe != m_keyframe)
			m_packets.clear();
		if (number != *m_number || m_packets.size() != count || !m_packets[index].isEmpty())
			return {};
		if (now >= m_deadline || packet.size() > MaxBytes - m_bytes) {
			m_packets.clear();
			return {};
		}
		m_bytes += packet.size();
		m_packets[index] = std::move(packet);
		if (++m_received != count)
			return {};
		QByteArray frame;
		frame.reserve(m_bytes);
		for (const auto &part : m_packets)
			frame.append(part);
		m_packets.clear();
		return frame;
	}

	Clock::time_point deadline() const { return m_deadline; }

	bool accepts(std::uint64_t generation) const {
		return generation <= m_generation && Clock::now() < m_deadline;
	}

private:
	std::uint64_t m_generation = 0;
	std::optional< std::uint64_t > m_number;
	Clock::time_point m_deadline{};
	bool m_keyframe = false;
	QList< QByteArray > m_packets;
	qsizetype m_bytes = 0;
	unsigned int m_received = 0;
};

class VideoStreams {
public:
	enum class Source { Camera, Display };
	struct Stream {
		std::uint32_t owner;
		std::uint32_t channel;
		Source source;
		unsigned int width;
		unsigned int height;
		std::unordered_map< std::uint32_t, std::uint64_t > viewers;
		TcpVideoFrame tcp;
		std::chrono::steady_clock::time_point nextKeyframe{};
		bool keyframePending = false;
		std::string previewRgb{};

		bool requestKeyframe(std::chrono::steady_clock::time_point now) {
			if (now < nextKeyframe)
				return false;
			keyframePending = false;
			nextKeyframe = now + std::chrono::milliseconds(250);
			return true;
		}
	};

	std::uint64_t generation() const { return m_generation; }

	bool currentSubscription(std::uint32_t id, std::uint32_t viewer, std::uint64_t generation) const {
		const auto *stream = find(id);
		if (!stream)
			return false;
		const auto it = stream->viewers.find(viewer);
		return it != stream->viewers.end() && it->second == generation;
	}

	std::uint32_t selectedStream(std::uint32_t viewer) const {
		const auto it = m_subscriptions.find(viewer);
		return it == m_subscriptions.end() ? 0 : it->second.back();
	}

	std::optional< std::uint32_t > publish(std::uint32_t owner, std::uint32_t channel, Source source,
										 unsigned int width, unsigned int height) {
		if (!VideoLimits::validSize(width, height, source == Source::Camera)
			|| m_streams.size() >= VideoLimits::MaxStreams || m_next == std::numeric_limits< std::uint32_t >::max())
			return std::nullopt;
		for (const auto &entry : m_streams) {
			if (entry.second.owner == owner && entry.second.source == source)
				return std::nullopt;
		}
		const auto id = m_next++;
		m_streams.emplace(id, Stream{ owner, channel, source, width, height, {}, {} });
		return id;
	}

	template< typename Visitor > void visitChannel(std::uint32_t channel, Visitor visitor) const {
		for (const auto &[id, stream] : m_streams) {
			if (stream.channel == channel)
				visitor(id, stream);
		}
	}

	Stream *find(std::uint32_t id) {
		const auto stream = m_streams.find(id);
		return stream == m_streams.end() ? nullptr : &stream->second;
	}

	const Stream *find(std::uint32_t id) const {
		const auto stream = m_streams.find(id);
		return stream == m_streams.end() ? nullptr : &stream->second;
	}

	bool subscribe(std::uint32_t id, std::uint32_t viewer, std::uint32_t channel) {
		auto stream = m_streams.find(id);
		if (stream == m_streams.end() || stream->second.channel != channel || stream->second.owner == viewer)
			return false;
		if (stream->second.viewers.contains(viewer))
			return true;
		auto &subscriptions = m_subscriptions[viewer];
		if (subscriptions.size() >= VideoLimits::MaxSubscriptions)
			return false;
		if (stream->second.viewers.empty()) {
			stream->second.nextKeyframe = {};
			stream->second.keyframePending = false;
		}
		stream->second.viewers.emplace(viewer, ++m_generation);
		subscriptions.push_back(id);
		return true;
	}

	void unsubscribe(std::uint32_t id, std::uint32_t viewer) {
		const auto stream = m_streams.find(id);
		if (stream != m_streams.end() && stream->second.viewers.erase(viewer))
			removeSubscription(viewer, id);
	}

	bool stop(std::uint32_t id, std::uint32_t owner) {
		const auto stream = m_streams.find(id);
		if (stream == m_streams.end() || stream->second.owner != owner)
			return false;
		for (const auto &viewer : stream->second.viewers)
			removeSubscription(viewer.first, id);
		m_streams.erase(stream);
		return true;
	}

	std::vector< std::uint32_t > revokePublications(std::uint32_t session) {
		std::vector< std::uint32_t > stopped;
		for (const auto &[id, stream] : m_streams) {
			if (stream.owner == session)
				stopped.push_back(id);
		}
		for (auto id : stopped)
			stop(id, session);
		return stopped;
	}

	std::vector< std::uint32_t > revoke(std::uint32_t session, std::vector< std::uint32_t > *changed = nullptr) {
		const auto subscriptions = m_subscriptions.find(session);
		if (subscriptions != m_subscriptions.end()) {
			for (auto id : subscriptions->second) {
				m_streams.at(id).viewers.erase(session);
				if (changed)
					changed->push_back(id);
			}
			m_subscriptions.erase(subscriptions);
		}
		return revokePublications(session);
	}

private:
	void removeSubscription(std::uint32_t viewer, std::uint32_t id) {
		auto it = m_subscriptions.find(viewer);
		std::erase(it->second, id);
		if (it->second.empty())
			m_subscriptions.erase(it);
	}

	std::unordered_map< std::uint32_t, std::vector< std::uint32_t > > m_subscriptions;
	std::uint64_t m_generation = 0;
	std::uint32_t m_next = 1;
	std::unordered_map< std::uint32_t, Stream > m_streams;
};
