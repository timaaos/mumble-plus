// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QByteArray>
#include <QList>

#include <cstdint>
#include <optional>
#include <utility>

// One assembly per subscribed stream. The owner resets it when the stream ends
// and supplies a monotonically increasing frame number within that stream.
class VideoFrameAssembly {
public:
	static constexpr int FragmentBytes = 960;
	static constexpr int MaxFragments = 256;

	std::optional< QByteArray > add(std::uint64_t frame, int index, int count, QByteArray payload) {
		if (count < 1 || count > MaxFragments || index < 0 || index >= count || payload.isEmpty()
			|| payload.size() > FragmentBytes || (index < count - 1 && payload.size() != FragmentBytes))
			return std::nullopt;

		if (!m_frame || frame > *m_frame) {
			m_frame = frame;
			m_fragments = QList< QByteArray >(count);
			m_received = 0;
		}
		if (frame != *m_frame || m_fragments.size() != count || !m_fragments[index].isEmpty())
			return std::nullopt;

		m_fragments[index] = std::move(payload);
		if (++m_received != count)
			return std::nullopt;

		QByteArray encoded;
		encoded.reserve((count - 1) * FragmentBytes + m_fragments.last().size());
		for (const auto &fragment : m_fragments)
			encoded.append(fragment);
		discardIncomplete();
		return encoded;
	}

	// Retain the sequence number so late fragments cannot restart this frame.
	void discardIncomplete() {
		m_fragments.clear();
		m_received = 0;
	}

private:
	std::optional< std::uint64_t > m_frame;
	QList< QByteArray > m_fragments;
	int m_received = 0;
};
