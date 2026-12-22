// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Owned by the Murmur control thread. Caller supplies authenticated session IDs
// and current channel membership. Revoke a session before moving or releasing it.
class VideoStreams {
public:
	enum class Source { Camera, Display };
	struct Stream {
		std::uint32_t owner;
		std::uint32_t channel;
		Source source;
		unsigned int width;
		unsigned int height;
		std::unordered_set< std::uint32_t > viewers;
	};

	std::optional< std::uint32_t > publish(std::uint32_t owner, std::uint32_t channel, Source source,
										 unsigned int width, unsigned int height) {
		if (width < 2 || height < 2 || width > 3840 || height > 2160 || width % 2 || height % 2
			|| m_streams.size() >= 128 || m_next == std::numeric_limits< std::uint32_t >::max())
			return std::nullopt;
		for (const auto &entry : m_streams) {
			if (entry.second.owner == owner && entry.second.source == source)
				return std::nullopt;
		}
		const auto id = m_next++;
		m_streams.emplace(id, Stream{ owner, channel, source, width, height, {} });
		return id;
	}

	template< typename Visitor > void visitChannel(std::uint32_t channel, Visitor visitor) const {
		for (const auto &[id, stream] : m_streams) {
			if (stream.channel == channel)
				visitor(id, stream);
		}
	}

	const Stream *find(std::uint32_t id) const {
		const auto stream = m_streams.find(id);
		return stream == m_streams.end() ? nullptr : &stream->second;
	}

	bool subscribe(std::uint32_t id, std::uint32_t viewer, std::uint32_t channel) {
		auto stream = m_streams.find(id);
		if (stream == m_streams.end() || stream->second.channel != channel || stream->second.owner == viewer)
			return false;
		stream->second.viewers.insert(viewer);
		return true;
	}

	void unsubscribe(std::uint32_t id, std::uint32_t viewer) {
		const auto stream = m_streams.find(id);
		if (stream != m_streams.end())
			stream->second.viewers.erase(viewer);
	}

	bool stop(std::uint32_t id, std::uint32_t owner) {
		const auto stream = m_streams.find(id);
		if (stream == m_streams.end() || stream->second.owner != owner)
			return false;
		m_streams.erase(stream);
		return true;
	}

	std::vector< std::uint32_t > revoke(std::uint32_t session) {
		std::vector< std::uint32_t > stopped;
		for (auto stream = m_streams.begin(); stream != m_streams.end();) {
			if (stream->second.owner == session) {
				stopped.push_back(stream->first);
				stream = m_streams.erase(stream);
			} else {
				stream->second.viewers.erase(session);
				++stream;
			}
		}
		return stopped;
	}

private:
	std::uint32_t m_next = 1;
	std::unordered_map< std::uint32_t, Stream > m_streams;
};
