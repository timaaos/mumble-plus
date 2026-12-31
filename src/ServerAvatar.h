// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QByteArray>

namespace ServerAvatar {
constexpr int MaxBytes = 256 * 1024;

// Check the PNG signature, IHDR length and type, and both dimensions before decoding.
inline bool hasValidHeader(const QByteArray &data) {
	static const QByteArray header = QByteArray::fromHex("89504e470d0a1a0a0000000d494844520000010000000100");
	return data.size() <= MaxBytes && data.startsWith(header);
}
inline bool validBanner(const QByteArray &data) {
	// 768 x 256 RGB/RGBA PNG, checked again after decoding by the client.
	static const QByteArray header = QByteArray::fromHex("89504e470d0a1a0a0000000d494844520000030000000100");
	return data.size() <= MaxBytes && data.startsWith(header);
}
constexpr int MaxProfileBanner = 32 * 1024;
inline bool validProfileBanner(const QByteArray &data) {
	static const QByteArray header = QByteArray::fromHex("89504e470d0a1a0a0000000d494844520000012c00000064");
	return data.size() <= MaxProfileBanner && data.startsWith(header);
}
} // namespace ServerAvatar
