// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "VideoLimits.h"

#include <QByteArray>
#include <opus.h>
#include <array>
#include <memory>

namespace ScreenAudio {
constexpr int Rate = 48000;
constexpr int Samples = 960;
constexpr int Channels = 2;
using Frame = std::array< opus_int16, Samples * Channels >;
constexpr int Bytes = Samples * Channels * 2;

class Encoder {
	std::unique_ptr< OpusEncoder, decltype(&opus_encoder_destroy) > m_encoder{
		opus_encoder_create(Rate, Channels, OPUS_APPLICATION_AUDIO, nullptr), opus_encoder_destroy
	};

public:
	Encoder() {
		if (m_encoder) {
			opus_encoder_ctl(m_encoder.get(), OPUS_SET_BITRATE(64000));
			opus_encoder_ctl(m_encoder.get(), OPUS_SET_COMPLEXITY(4));
		}
	}
	QByteArray encode(const Frame &frame) {
		if (!m_encoder)
			return {};
		QByteArray packet(VideoLimits::MaxScreenAudioBytes, Qt::Uninitialized);
		const int length = opus_encode(m_encoder.get(), frame.data(), Samples,
									   reinterpret_cast< unsigned char * >(packet.data()), VideoLimits::MaxScreenAudioBytes);
		if (length <= 0)
			return {};
		packet.resize(length);
		return packet;
	}
};

class Decoder {
	std::unique_ptr< OpusDecoder, decltype(&opus_decoder_destroy) > m_decoder{
		opus_decoder_create(Rate, Channels, nullptr), opus_decoder_destroy
	};

public:
	bool decode(const QByteArray &packet, Frame &frame) {
		if (!m_decoder || packet.isEmpty() || packet.size() > VideoLimits::MaxScreenAudioBytes)
			return false;
		const auto *data = reinterpret_cast< const unsigned char * >(packet.constData());
		const auto length = static_cast< int >(packet.size());
		return opus_packet_get_nb_samples(data, length, Rate) == Samples
			   && opus_decode(m_decoder.get(), data, length, frame.data(), Samples, 0) == Samples;
	}
};
} // namespace ScreenAudio
