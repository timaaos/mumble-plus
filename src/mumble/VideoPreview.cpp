// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"

#include <QAction>
#include <QCameraDevice>
#include <QGuiApplication>
#include <QHideEvent>
#include <QInputDialog>
#include <QMediaDevices>
#include <QPermission>
#include <QPointer>
#include <QScreen>
#include <QStringList>
#include <QVideoFrame>
#include <QVideoSink>

namespace {
int selectSource(QWidget &parent, const QString &title, const QStringList &sources) {
	if (sources.isEmpty()) {
		return -1;
	}
	bool accepted = false;
	const QString selected =
		QInputDialog::getItem(&parent, title, VideoPreview::tr("Source:"), sources, 0, false, &accepted);
	return accepted ? static_cast< int >(sources.indexOf(selected)) : -1;
}
} // namespace

VideoPreview::VideoPreview(QWidget *parent)
	: QWidget(parent), m_session(this), m_screen(this), m_window(this), m_camera(this), m_video(this), m_status(this),
	  m_toolbar(this), m_layout(this) {
	setObjectName(QLatin1String("VideoPreview"));
	setAttribute(Qt::WA_StyledBackground);
 setStyleSheet(QStringLiteral("QWidget#VideoPreview { background: palette(base); border-radius: 10px; }"));
 setMinimumHeight(160);
	m_video.setMinimumSize(160, 90);
	m_status.setWordWrap(true);
	m_status.setObjectName(QLatin1String("VideoPreviewStatus"));
	m_status.setTextFormat(Qt::PlainText);
	m_toolbar.setMovable(false);
	m_toolbar.addAction(tr("Stop preview"), this, &VideoPreview::stop);
	m_layout.setContentsMargins(8, 8, 8, 8);
	m_layout.addWidget(&m_status);
	m_layout.addWidget(&m_video, 1);
	m_layout.addWidget(&m_toolbar);
	m_session.setVideoOutput(&m_video);
	connect(&m_screen, &QScreenCapture::errorOccurred, this, [this](QScreenCapture::Error, const QString &error) {
		if (m_session.screenCapture() == &m_screen) {
			showError(error);
		}
	});
	connect(&m_window, &QWindowCapture::errorOccurred, this, [this](QWindowCapture::Error, const QString &error) {
		if (m_session.windowCapture() == &m_window) {
			showError(error);
		}
	});
	connect(&m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &error) {
		if (m_session.camera() == &m_camera) {
			showError(error);
		}
	});
	connect(&m_screen, &QScreenCapture::activeChanged, this, [this](bool active) {
		if (!active && m_session.screenCapture() == &m_screen) {
			stop();
		}
	});
	connect(&m_window, &QWindowCapture::activeChanged, this, [this](bool active) {
		if (!active && m_session.windowCapture() == &m_window) {
			stop();
		}
	});
	connect(&m_camera, &QCamera::activeChanged, this, [this](bool active) {
		if (!active && m_session.camera() == &m_camera) {
			stop();
		}
	});
	hide();
}

VideoPreview::~VideoPreview() {
	stop();
}

void VideoPreview::beginPreview(const QString &source) {
	stop();
	m_status.setText(tr("Local preview — not shared: %1").arg(source));
	show();
	emit previewVisible(true);
}

void VideoPreview::stop() {
	if (m_stopping) {
		return;
	}
	m_stopping = true;
	++m_generation;
	m_screen.stop();
	m_window.stop();
	m_camera.stop();
	m_session.setScreenCapture(nullptr);
	m_session.setWindowCapture(nullptr);
	m_session.setCamera(nullptr);
	m_video.videoSink()->setVideoFrame(QVideoFrame());
	hide();
	m_stopping = false;
	emit previewVisible(false);
}

void VideoPreview::hideEvent(QHideEvent *event) {
	QWidget::hideEvent(event);
	stop();
}

void VideoPreview::showError(const QString &message) {
	stop();
	m_status.setText(tr("Preview unavailable: %1").arg(message));
	show();
	emit previewVisible(true);
}

void VideoPreview::previewScreen() {
	// Wayland's portal owns source selection, including permission to capture it.
	if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
		beginPreview(tr("Screen or window selected in the system dialog"));
		m_session.setScreenCapture(&m_screen);
		m_screen.start();
		return;
	}
	QList< QPointer< QScreen > > screens;
	QStringList sources;
	for (QScreen *screen : QGuiApplication::screens()) {
		screens.append(screen);
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(screen->name()));
	}
	if (sources.isEmpty()) {
		showError(tr("No screens are available."));
		return;
	}
	const int index = selectSource(*this, tr("Preview screen"), sources);
	if (index < 0) {
		return;
	}
	if (!screens[index]) {
		showError(tr("The selected screen was disconnected."));
		return;
	}
	beginPreview(sources[index]);
	m_screen.setScreen(screens[index]);
	m_session.setScreenCapture(&m_screen);
	m_screen.start();
}

void VideoPreview::previewWindow() {
	if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
		previewScreen();
		return;
	}
	const QList< QCapturableWindow > windows = QWindowCapture::capturableWindows();
	QStringList sources;
	for (const QCapturableWindow &window : windows) {
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(window.description()));
	}
	if (sources.isEmpty()) {
		showError(tr("No capturable windows are available."));
		return;
	}
	const int index = selectSource(*this, tr("Preview window"), sources);
	if (index < 0) {
		return;
	}
	beginPreview(sources[index]);
	m_window.setWindow(windows[index]);
	m_session.setWindowCapture(&m_window);
	m_window.start();
}

void VideoPreview::previewCamera() {
	const QList< QCameraDevice > cameras = QMediaDevices::videoInputs();
	QStringList sources;
	for (const QCameraDevice &camera : cameras) {
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(camera.description()));
	}
	if (sources.isEmpty()) {
		showError(tr("No cameras are available."));
		return;
	}
	const int index = selectSource(*this, tr("Preview camera"), sources);
	if (index < 0) {
		return;
	}
	beginPreview(sources[index]);
	const std::uint64_t generation = m_generation;
	const QCameraDevice camera     = cameras[index];
	QCoreApplication::instance()->requestPermission(QCameraPermission(), this,
													[this, generation, camera](const QPermission &permission) {
														if (generation != m_generation) {
															return;
														}
														if (permission.status() != Qt::PermissionStatus::Granted) {
															showError(tr("Camera permission was denied."));
															return;
														}
														m_camera.setCameraDevice(camera);
														m_session.setCamera(&m_camera);
														m_camera.start();
													});
}
