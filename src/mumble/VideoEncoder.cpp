// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoEncoder.h"
#include "VideoLimits.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/opt.h>
}

#include <cstring>

struct VideoEncoder::State {
	AVCodecContext *context = nullptr;
	AVFrame *frame = nullptr;
	AVPacket *packet = nullptr;
	std::int64_t nextPts = 0;

	~State() {
		av_packet_free(&packet);
		av_frame_free(&frame);
		avcodec_free_context(&context);
	}
};

VideoEncoder::VideoEncoder() : m_state(std::make_unique< State >()) {}
VideoEncoder::~VideoEncoder() = default;

std::unique_ptr< VideoEncoder > VideoEncoder::create(int width, int height, int fps, int bitrate) {
	if (!VideoLimits::validSize(static_cast< unsigned int >(width), static_cast< unsigned int >(height))
		|| fps < 1 || fps > 60 || bitrate < 1 || bitrate > 20000000)
		return {};

	const auto *codec = avcodec_find_encoder_by_name("libvpx");
	if (!codec)
		return {};

	auto encoder = std::unique_ptr< VideoEncoder >(new VideoEncoder());
	auto &state = *encoder->m_state;
	state.context = avcodec_alloc_context3(codec);
	state.frame = av_frame_alloc();
	state.packet = av_packet_alloc();
	if (!state.context || !state.frame || !state.packet)
		return {};

	auto *context = state.context;
	context->width = width;
	context->height = height;
	context->pix_fmt = AV_PIX_FMT_YUV420P;
	context->time_base = { 1, fps };
	context->framerate = { fps, 1 };
	context->bit_rate = bitrate;
	context->gop_size = fps;
	context->max_b_frames = 0;
	context->thread_count = 2;
	if (av_opt_set(context->priv_data, "deadline", "realtime", 0) < 0
		|| av_opt_set_int(context->priv_data, "cpu-used", 6, 0) < 0
		|| av_opt_set_int(context->priv_data, "lag-in-frames", 0, 0) < 0
		|| avcodec_open2(context, codec, nullptr) < 0)
		return {};

	state.frame->format = context->pix_fmt;
	state.frame->width = width;
	state.frame->height = height;
	if (av_frame_get_buffer(state.frame, 0) < 0)
		return {};
	return encoder;
}

std::optional< VideoEncoder::Packet > VideoEncoder::encode(std::span< const std::uint8_t > i420, bool keyframe) {
	auto &state = *m_state;
	auto *frame = state.frame;
	const auto area = static_cast< std::size_t >(frame->width * frame->height);
	if (i420.size() != area + area / 2 || av_frame_make_writable(frame) < 0)
		return std::nullopt;
	const auto *source = i420.data();
	for (int plane = 0; plane < 3; ++plane) {
		const int width = plane == 0 ? frame->width : frame->width / 2;
		const int height = plane == 0 ? frame->height : frame->height / 2;
		for (int row = 0; row < height; ++row) {
			std::memcpy(frame->data[plane] + row * frame->linesize[plane], source,
						static_cast< std::size_t >(width));
			source += width;
		}
	}
	frame->pts = state.nextPts++;
	frame->pict_type = keyframe ? AV_PICTURE_TYPE_I : AV_PICTURE_TYPE_NONE;
	if (avcodec_send_frame(state.context, frame) < 0 || avcodec_receive_packet(state.context, state.packet) < 0)
		return std::nullopt;
	auto *packet = state.packet;
	Packet result{ { packet->data, packet->data + packet->size }, (packet->flags & AV_PKT_FLAG_KEY) != 0 };
	av_packet_unref(packet);
	return result;
}

struct VideoDecoder::State {
	AVCodecContext *context = nullptr;
	AVFrame *frame = nullptr;
	AVPacket *packet = nullptr;
	int width = 0;
	int height = 0;

	~State() {
		av_packet_free(&packet);
		av_frame_free(&frame);
		avcodec_free_context(&context);
	}
};

VideoDecoder::VideoDecoder() : m_state(std::make_unique< State >()) {}
VideoDecoder::~VideoDecoder() = default;

std::unique_ptr< VideoDecoder > VideoDecoder::create(int width, int height) {
	if (!VideoLimits::validSize(static_cast< unsigned int >(width), static_cast< unsigned int >(height)))
		return {};
	const auto *codec = avcodec_find_decoder(AV_CODEC_ID_VP8);
	if (!codec)
		return {};

	auto decoder = std::unique_ptr< VideoDecoder >(new VideoDecoder());
	auto &state = *decoder->m_state;
	state.width = width;
	state.height = height;
	state.context = avcodec_alloc_context3(codec);
	state.frame = av_frame_alloc();
	state.packet = av_packet_alloc();
	if (!state.context || !state.frame || !state.packet)
		return {};
	state.context->max_pixels = 1344LL * 768;
	state.context->thread_count = 1;
	if (avcodec_open2(state.context, codec, nullptr) < 0)
		return {};
	return decoder;
}

void VideoDecoder::reset() {
	avcodec_flush_buffers(m_state->context);
	av_frame_unref(m_state->frame);
}

std::optional< std::vector< std::uint8_t > > VideoDecoder::decode(std::span< const std::uint8_t > bytes) {
	auto &state = *m_state;
	if (!VideoLimits::fitsBurst(bytes.size(), false)
		|| !VideoLimits::matchesFrameSize(bytes, static_cast< unsigned int >(state.width),
										 static_cast< unsigned int >(state.height))) {
		reset();
		return std::nullopt;
	}
	if (av_new_packet(state.packet, static_cast< int >(bytes.size())) < 0)
		return std::nullopt;
	std::memcpy(state.packet->data, bytes.data(), bytes.size());
	const int sent = avcodec_send_packet(state.context, state.packet);
	av_packet_unref(state.packet);
	if (sent < 0 || avcodec_receive_frame(state.context, state.frame) < 0) {
		reset();
		return std::nullopt;
	}

	auto *frame = state.frame;
	if (frame->format != AV_PIX_FMT_YUV420P || frame->width != state.width || frame->height != state.height
		|| (frame->flags & AV_FRAME_FLAG_CORRUPT)) {
		reset();
		return std::nullopt;
	}

	const auto area = static_cast< std::size_t >(state.width * state.height);
	std::vector< std::uint8_t > pixels(area + area / 2);
	auto *dest = pixels.data();
	for (int plane = 0; plane < 3; ++plane) {
		const int width = plane == 0 ? state.width : state.width / 2;
		const int height = plane == 0 ? state.height : state.height / 2;
		for (int row = 0; row < height; ++row) {
			std::memcpy(dest, frame->data[plane] + row * frame->linesize[plane], static_cast< std::size_t >(width));
			dest += width;
		}
	}
	av_frame_unref(frame);
	return pixels;
}
