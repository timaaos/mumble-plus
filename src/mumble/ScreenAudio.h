// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QObject>
#include <memory>

class QMenu;
class QToolButton;

class ScreenAudioSender final : public QObject {
public:
	ScreenAudioSender(QMenu *sharing, QMenu *video);
	~ScreenAudioSender() override;
	void published(unsigned int stream, QObject *preview);
	void viewers(unsigned int stream, unsigned int count);
	void stop(unsigned int stream = 0);

private:
	struct State;
	std::unique_ptr< State > m_state;
};

void attachScreenAudio(QToolButton *button, unsigned int stream, unsigned int owner);
