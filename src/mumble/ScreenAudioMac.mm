// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ScreenAudioCapture.h"

#import <ScreenCaptureKit/ScreenCaptureKit.h>
#include <algorithm>
#include <cmath>

struct MacAudioState {
	ScreenAudio::Buffer buffer;
	std::atomic_bool failed{ false };
};

API_AVAILABLE(macos(13.0))
@interface MumbleSoundOutput : NSObject <SCStreamOutput, SCStreamDelegate> {
@public
	std::shared_ptr< MacAudioState > state;
}
@end

@implementation MumbleSoundOutput
- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error {
	(void)stream;
	(void)error;
	state->failed = true;
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type {
	(void)stream;
	if (type != SCStreamOutputTypeAudio || !CMSampleBufferDataIsReady(sample))
		return;
	const auto *format = CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sample));
	if (!format || format->mSampleRate != ScreenAudio::Rate || format->mChannelsPerFrame != 2
		|| format->mFormatID != kAudioFormatLinearPCM || format->mBitsPerChannel != 32
		|| !(format->mFormatFlags & kAudioFormatFlagIsFloat)) {
		state->failed = true;
		return;
	}
	struct {
		AudioBufferList list;
		AudioBuffer second;
	} buffers{};
	CMBlockBufferRef block = nullptr;
	const auto status = CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
		sample, nullptr, &buffers.list, sizeof(buffers), nullptr, nullptr, 0, &block);
	if (status != noErr)
		return;
	const bool planar = (format->mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0;
	const auto count = CMSampleBufferGetNumSamples(sample);
	const auto &left = buffers.list.mBuffers[0];
	const auto &right = planar ? buffers.second : left;
	const auto stride = planar ? 1 : 2;
	if (buffers.list.mNumberBuffers == (planar ? 2u : 1u) && left.mData && right.mData && count > 0 && count <= 4096
		&& static_cast< std::size_t >(count * stride) * sizeof(float) <= std::min(left.mDataByteSize, right.mDataByteSize)) {
		std::array< opus_int16, 8192 > pcm;
		for (std::size_t i = 0; i < static_cast< std::size_t >(count) * 2; ++i) {
			const auto *data = static_cast< const float * >((i % 2 ? right : left).mData);
			const auto value = data[planar ? i / 2 : i];
			pcm[i] = std::isfinite(value) ? static_cast< opus_int16 >(std::clamp(value, -1.0f, 1.0f) * 32767) : 0;
		}
		state->buffer.append(pcm.data(), static_cast< std::size_t >(count) * 4);
	}
	if (block)
		CFRelease(block);
}
@end

namespace ScreenAudio {
namespace {
struct API_AVAILABLE(macos(13.0)) Session {
	SCStream *stream = nil;
	MumbleSoundOutput *output = [MumbleSoundOutput new];

	~Session() {
		[stream stopCaptureWithCompletionHandler:nil];
	}
};

class API_AVAILABLE(macos(13.0)) MacCapture final : public Capture {
	std::shared_ptr< Session > session = std::make_shared< Session >();
	std::shared_ptr< MacAudioState > state = std::make_shared< MacAudioState >();

public:
	explicit MacCapture(std::uint64_t windowId) {
		session->output->state = state;
		std::weak_ptr< Session > pending = session;
		auto result = state;
		[SCShareableContent getShareableContentExcludingDesktopWindows:YES onScreenWindowsOnly:NO
			completionHandler:^(SCShareableContent *content, NSError *error) {
				dispatch_async(dispatch_get_main_queue(), ^{
					auto current = pending.lock();
					if (!current)
						return;
					SCDisplay *display = content.displays.firstObject;
					if (error || !display) {
						result->failed = true;
						return;
					}
					SCContentFilter *filter = nil;
					if (windowId) {
						for (SCWindow *window in content.windows) {
							if (window.windowID == windowId && window.owningApplication
								&& window.owningApplication.processID != NSProcessInfo.processInfo.processIdentifier) {
								filter = [[SCContentFilter alloc] initWithDisplay:display
									includingApplications:@[window.owningApplication] exceptingWindows:@[]];
								break;
							}
						}
					} else {
						filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:@[]];
					}
					if (!filter) {
						result->failed = true;
						return;
					}
					SCStreamConfiguration *config = [SCStreamConfiguration new];
					config.capturesAudio = YES;
					config.excludesCurrentProcessAudio = YES;
					config.sampleRate = Rate;
					config.channelCount = Channels;
					config.width = 16;
					config.height = 16;
					current->stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:current->output];
					NSError *failure = nil;
					if (![current->stream addStreamOutput:current->output type:SCStreamOutputTypeAudio
							sampleHandlerQueue:dispatch_queue_create("MumblePlus.Sound", DISPATCH_QUEUE_SERIAL)
							error:&failure]) {
						result->failed = true;
						return;
					}
					[current->stream startCaptureWithCompletionHandler:^(NSError *startError) {
						if (startError)
							result->failed = true;
					}];
				});
			}];
	}

	bool read(Frame &frame) override {
		failed = state->failed.load();
		return state->buffer.read(frame);
	}
};
} // namespace

std::unique_ptr< Capture > start(std::uint64_t windowId) {
	if (@available(macOS 13.0, *))
		return std::make_unique< MacCapture >(windowId);
	return {};
}
} // namespace ScreenAudio
