// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_VIDEOPREVIEW_H_
#define MUMBLE_MUMBLE_VIDEOPREVIEW_H_

#include <QCamera>
#include <QLabel>
#include <QMediaCaptureSession>
#include <QScreenCapture>
#include <QToolBar>
#include <QVBoxLayout>
#include <QVideoWidget>
#include <QWidget>
#include <QWindowCapture>

#include <cstdint>

class VideoPreview : public QWidget {
	Q_OBJECT
public:
	explicit VideoPreview(QWidget *parent = nullptr);
	~VideoPreview() override;
	void previewScreen();
	void previewWindow();
	void previewCamera();
	void stop();

signals:
	void previewVisible(bool visible);

protected:
	void hideEvent(QHideEvent *event) override;

private:
	void beginPreview(const QString &source);
	void showError(const QString &message);

	QMediaCaptureSession m_session;
	QScreenCapture m_screen;
	QWindowCapture m_window;
	QCamera m_camera;
	QVideoWidget m_video;
	QLabel m_status;
	QToolBar m_toolbar;
	QVBoxLayout m_layout;
	std::uint64_t m_generation = 0;
	bool m_stopping            = false;
};

#endif // MUMBLE_MUMBLE_VIDEOPREVIEW_H_
