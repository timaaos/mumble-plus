// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "MumbleProtocol.h"

#include <QByteArray>
#include <QtEndian>

namespace VideoTransport {
constexpr std::uint64_t ProbeTimeoutUs = 20'000'000;

constexpr bool freshProbe(std::uint64_t now, std::uint64_t sent) {
	return sent <= now && now - sent < ProbeTimeoutUs;
}

inline QByteArray tunnel(const char *data, int size) {
	QByteArray wire(6, Qt::Uninitialized);
	auto *header = reinterpret_cast< unsigned char * >(wire.data());
	qToBigEndian(static_cast< quint16 >(mumble::Protocol::TCPMessageType::UDPTunnel), header);
	qToBigEndian(static_cast< quint32 >(size), header + 2);
	wire.append(data, size);
	return wire;
}
} // namespace VideoTransport
