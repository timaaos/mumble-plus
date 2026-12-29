// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

// The rest of the client targets an older Windows SDK API surface.
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#undef NTDDI_VERSION
#define NTDDI_VERSION NTDDI_WIN10_FE
#include <sdkddkver.h>
#include "ScreenAudioCapture.h"

#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl.h>
#include <tlhelp32.h>

#include <unordered_map>

#include <thread>

namespace ScreenAudio {
namespace {
using namespace Microsoft::WRL;

class Activation final : public RuntimeClass< RuntimeClassFlags< ClassicCom >,
											 IActivateAudioInterfaceCompletionHandler, FtmBase > {
public:
	HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
	ComPtr< IAudioClient > client;

	~Activation() {
		if (ready)
			CloseHandle(ready);
	}

	STDMETHODIMP ActivateCompleted(IActivateAudioInterfaceAsyncOperation *operation) override {
		HRESULT status = E_FAIL;
		ComPtr< IUnknown > result;
		if (SUCCEEDED(operation->GetActivateResult(&status, &result)) && SUCCEEDED(status) && result)
			result.As(&client);
		SetEvent(ready);
		return S_OK;
	}
};

// Including a launcher (e.g. a terminal that started Mumble) would
// also include this client's voice playback in its process tree.
bool canIncludeTree(DWORD process) {
	const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	if (snapshot == INVALID_HANDLE_VALUE)
		return false;
	PROCESSENTRY32W entry{};
	entry.dwSize = sizeof(entry);
	std::unordered_map< DWORD, DWORD > parents;
	if (Process32FirstW(snapshot, &entry)) {
		do {
			parents.emplace(entry.th32ProcessID, entry.th32ParentProcessID);
		} while (Process32NextW(snapshot, &entry));
	}
	CloseHandle(snapshot);
	DWORD current = GetCurrentProcessId();
	if (!parents.contains(current) || !parents.contains(process))
		return false;
	while (current) {
		if (current == process)
			return false;
		auto node = parents.extract(current);
		if (node.empty())
			break;
		current = node.mapped();
	}
	return true;
}

class ProcessCapture final : public Capture {
	Buffer pcm;
	// Destroyed first so no callback can write to pcm after teardown.
	std::jthread thread;

	bool run(std::stop_token stop, DWORD process) {
		if (process && !canIncludeTree(process))
			return false;
		auto callback = Make< Activation >();
		if (!callback || !callback->ready)
			return false;
		AUDIOCLIENT_ACTIVATION_PARAMS params{};
		params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
		params.ProcessLoopbackParams.TargetProcessId = process ? process : GetCurrentProcessId();
		params.ProcessLoopbackParams.ProcessLoopbackMode =
			process ? PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE : PROCESS_LOOPBACK_MODE_EXCLUDE_TARGET_PROCESS_TREE;
		PROPVARIANT options{};
		options.vt = VT_BLOB;
		options.blob.cbSize = sizeof(params);
		options.blob.pBlobData = reinterpret_cast< BYTE * >(&params);
		ComPtr< IActivateAudioInterfaceAsyncOperation > operation;
		if (FAILED(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
											  &options, callback.Get(), &operation)))
			return false;
		for (int i = 0; i < 100; ++i) {
			if (stop.stop_requested())
				return true;
			const auto result = WaitForSingleObject(callback->ready, 50);
			if (result == WAIT_OBJECT_0)
				break;
			if (result != WAIT_TIMEOUT || i == 99)
				return false;
		}
		const auto &client = callback->client;
		WAVEFORMATEX format{};
		format.wFormatTag = WAVE_FORMAT_PCM;
		format.nChannels = Channels;
		format.nSamplesPerSec = Rate;
		format.wBitsPerSample = 16;
		format.nBlockAlign = Channels * 2;
		format.nAvgBytesPerSec = Rate * format.nBlockAlign;
		if (!client || FAILED(client->Initialize(AUDCLNT_SHAREMODE_SHARED,
							 AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
							 200000, 0, &format, nullptr)))
			return false;
		ComPtr< IAudioCaptureClient > capture;
		if (FAILED(client->GetService(IID_PPV_ARGS(&capture))) || FAILED(client->Start()))
			return false;
		while (!stop.stop_requested()) {
			UINT32 frames = 0;
			if (FAILED(capture->GetNextPacketSize(&frames)))
				return false;
			if (!frames) {
				Sleep(5);
				continue;
			}
			BYTE *data = nullptr;
			DWORD flags = 0;
			if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
				return false;
			if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
				pcm.append(data, static_cast< std::size_t >(frames) * format.nBlockAlign);
			if (FAILED(capture->ReleaseBuffer(frames)))
				return false;
		}
		client->Stop();
		return true;
	}

public:
	explicit ProcessCapture(DWORD pid) : thread([this, pid](std::stop_token stop) {
		if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
			failed = true;
			return;
		}
		failed = !run(stop, pid);
		CoUninitialize();
	}) {}

	bool read(Frame &frame) override { return pcm.read(frame); }
};
} // namespace

std::unique_ptr< Capture > start(std::uint64_t process) {
	return std::make_unique< ProcessCapture >(static_cast< DWORD >(process));
}
} // namespace ScreenAudio
