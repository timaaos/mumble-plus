// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <cstdint>
#include <span>

namespace VideoLimits {
constexpr unsigned int MaxWidth = 1280;
constexpr unsigned int MaxHeight = 720;
// Leave room for camera, audio and fragmentation within the UDP ingress budget.
constexpr int ScreenFps = 30;
constexpr int ScreenBitrate = 2000000;
constexpr int TcpScreenFps = 10;
constexpr int TcpScreenBitrate = 480000;
constexpr int PreviewWidth = 16;
constexpr int PreviewHeight = 9;
constexpr int PreviewBytes = PreviewWidth * PreviewHeight * 3;
constexpr int MaxStreams = 128;
constexpr int MaxSubscriptions = 16;
constexpr int MaxScreenAudioBytes = 320;
constexpr bool validScreenAudio(unsigned int index, unsigned int count, bool keyframe, std::size_t bytes) {
	return index == 0 && count == 1 && !keyframe && bytes > 0 && bytes <= MaxScreenAudioBytes;
}

constexpr int FragmentBytes = 960;
constexpr int TcpBurstBytes = 64000;
constexpr int UdpBurstBytes = 96 * 1024;
constexpr int FragmentOverhead = 64;
constexpr int MaxFragments = UdpBurstBytes / (FragmentBytes + FragmentOverhead);

// Keep each source within its transport budget and recover one step at a time.
class Bitrate {
public:
	explicit Bitrate(int target) : m_target(target) {}
	int target() const { return m_target; }
	int current() const { return m_target >> m_level; }
	void reset(int target) {
		m_target = target;
		m_level = 0;
	}
	bool reduce() {
		if (m_level >= 2)
			return false;
		++m_level;
		return true;
	}
	bool restore() {
		if (!m_level)
			return false;
		--m_level;
		return true;
	}

private:
	int m_target;
	int m_level = 0;
};

constexpr bool fitsBurst(std::size_t payload, bool tcp) {
	const auto budget = tcp ? TcpBurstBytes : UdpBurstBytes;
	if (!payload || payload > static_cast< std::size_t >(budget))
		return false;
	const auto count = (payload + FragmentBytes - 1) / FragmentBytes;
	return payload + count * FragmentOverhead <= static_cast< std::size_t >(budget);
}

constexpr bool validFragment(unsigned int index, unsigned int count, std::size_t bytes) {
	return count > 0 && count <= MaxFragments && index < count && bytes > 0 && bytes <= FragmentBytes
		   && (index + 1 == count || bytes == FragmentBytes);
}

constexpr bool validSize(unsigned int width, unsigned int height, bool camera = false) {
	return width >= 2 && height >= 2 && width <= (camera ? 640u : MaxWidth)
		   && height <= (camera ? 360u : MaxHeight) && !(width % 2) && !(height % 2);
}

// VP8 keyframes carry their own dimensions. Reject mismatches before FFmpeg
// allocates a picture, even when the advertised dimensions were valid.
inline bool matchesFrameSize(std::span< const std::uint8_t > bytes, unsigned int width, unsigned int height) {
	if (bytes.size() < 3)
		return false;
	if (bytes[0] & 1)
		return true;
	if (bytes.size() < 10 || bytes[3] != 0x9d || bytes[4] != 0x01 || bytes[5] != 0x2a)
		return false;
	const unsigned int codedWidth = bytes[6] | ((bytes[7] & 0x3fu) << 8);
	const unsigned int codedHeight = bytes[8] | ((bytes[9] & 0x3fu) << 8);
	return codedWidth == width && codedHeight == height;
}
inline bool validFrameHeader(std::span< const std::uint8_t > data, bool keyframe, unsigned int width,
							 unsigned int height) {
	return !data.empty() && keyframe == !(data[0] & 1) && matchesFrameSize(data, width, height);
}
} // namespace VideoLimits
