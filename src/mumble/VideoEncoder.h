// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <vector>

class VideoEncoder {
public:
	struct Packet {
		std::vector< std::uint8_t > bytes;
		bool keyframe;
	};

	static std::unique_ptr< VideoEncoder > create(int width, int height, int fps, int bitrate);
	~VideoEncoder();

	// Input is tightly packed I420 in Y, U, V order. Call from one encoder thread.
	// A missing packet means the input or encode failed, or the encoder has no output yet.
	std::optional< Packet > encode(std::span< const std::uint8_t > i420, bool keyframe = false);

private:
	VideoEncoder();
	struct State;
	std::unique_ptr< State > m_state;
};

class VideoDecoder {
public:
	static std::unique_ptr< VideoDecoder > create(int width, int height);
	~VideoDecoder();

	// Produces tightly packed I420. Reset after a missing frame and resume at a keyframe.
	std::optional< std::vector< std::uint8_t > > decode(std::span< const std::uint8_t > bytes);
	void reset();

private:
	VideoDecoder();
	struct State;
	std::unique_ptr< State > m_state;
};
