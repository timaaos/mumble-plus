// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"

#ifdef USE_VIDEO_CODEC
# include "VideoEncoder.h"
# include <QFutureWatcher>
# include <QImage>
# include <QtConcurrentRun>
# include <QTimer>
extern "C" {
# include <libswscale/swscale.h>
}
#endif

#include <QAction>
#include <QCameraDevice>
#include <QGuiApplication>
#include <QHideEvent>
#include <QInputDialog>
#include <QMediaDevices>
#include <QMessageBox>
#include <QPermission>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScreen>
#include <QStringList>
#include <QVideoFrame>
#include <QVideoSink>

namespace {
#ifdef USE_VIDEO_CODEC
class CodecPreview : public QObject {
public:
	CodecPreview(QVideoSink &sink, QAction &action, QObject *parent, int fps, int bitrate, QSize limit)
		: QObject(parent), m_sink(sink), m_action(action), m_fps(fps), m_bitrate(bitrate), m_limit(limit) {
		m_timer.setInterval(1000 / fps);
		connect(&sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
			m_pending = frame.isValid();
			if (!m_pending)
				m_state.reset();
		});
		connect(&action, &QAction::toggled, this, [this](bool enabled) {
			if (enabled) {
				m_timer.start();
			} else {
				m_timer.stop();
				m_state.reset();
			}
		});
		connect(&m_result, &QFutureWatcher< std::optional< std::size_t > >::finished, this, [this]() {
			m_busy = false;
			const auto finishedState = std::move(m_jobState);
			if (finishedState != m_state || !m_action.isChecked())
				return;
			if (const auto bytes = m_result.result())
				m_action.setToolTip(VideoPreview::tr("Latest VP8 frame: %1 bytes (local only)").arg(*bytes));
			else if (!finishedState->encoder) {
				m_action.setToolTip(VideoPreview::tr("VP8 encoder unavailable"));
				m_action.setChecked(false);
			}
		});
		connect(&m_timer, &QTimer::timeout, this, &CodecPreview::encodeLatest);
	}

private:
	struct EncodingState {
		QSize size;
		std::unique_ptr< VideoEncoder > encoder;
	};

	void encodeLatest() {
		if (m_busy || !m_pending)
			return;
		m_pending = false;
		const auto image = m_sink.videoFrame().toImage();
		if (image.isNull())
			return;
		if (!m_state)
			m_state = std::make_shared< EncodingState >();
		m_jobState = m_state;
		m_busy = true;
		m_result.setFuture(QtConcurrent::run(&CodecPreview::encodeImage, m_jobState, image, m_limit, m_fps, m_bitrate));
	}

	static std::optional< std::size_t > encodeImage(const std::shared_ptr< EncodingState > &state,
												 const QImage &captured, QSize limit, int fps, int bitrate) {
		const auto image = captured.convertToFormat(QImage::Format_RGBA8888);
		if (image.isNull())
			return std::nullopt;
		auto size = image.size();
		if (size.width() > limit.width() || size.height() > limit.height())
			size.scale(limit, Qt::KeepAspectRatio);
		const int width = size.width() & ~1;
		const int height = size.height() & ~1;
		if (width < 2 || height < 2)
			return std::nullopt;
		if (!state->encoder || state->size != QSize(width, height)) {
			state->size = QSize(width, height);
			state->encoder = VideoEncoder::create(width, height, fps, bitrate);
			if (!state->encoder)
				return std::nullopt;
		}
		auto *scaler = sws_getContext(image.width(), image.height(), AV_PIX_FMT_RGBA, width, height,
									  AV_PIX_FMT_YUV420P, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
		if (!scaler)
			return std::nullopt;
		const auto area = static_cast< std::size_t >(width * height);
		std::vector< std::uint8_t > pixels(area + area / 2);
		const std::uint8_t *source[] = { image.constBits(), nullptr, nullptr, nullptr };
		const int sourceStride[] = { static_cast< int >(image.bytesPerLine()), 0, 0, 0 };
		std::uint8_t *dest[] = { pixels.data(), pixels.data() + area, pixels.data() + area + area / 4, nullptr };
		const int destStride[] = { width, width / 2, width / 2, 0 };
		const int rows = sws_scale(scaler, source, sourceStride, 0, image.height(), dest, destStride);
		sws_freeContext(scaler);
		if (rows == height) {
			if (const auto packet = state->encoder->encode(pixels))
				return packet->bytes.size();
		}
		return std::nullopt;
	}

	QVideoSink &m_sink;
	QAction &m_action;
	int m_fps;
	int m_bitrate;
	QSize m_limit;
	QTimer m_timer;
	bool m_pending = false;
	bool m_busy = false;
	std::shared_ptr< EncodingState > m_state;
	std::shared_ptr< EncodingState > m_jobState;
	QFutureWatcher< std::optional< std::size_t > > m_result;
};
#endif
class VideoTile : public QWidget {
public:
	VideoTile(const QString &title, QSize sourceRatio, QWidget *parent)
		: QWidget(parent), button(title, this), m_sourceRatio(sourceRatio) {
		button.setToolTip(title);
	}

	QPushButton button;

	void setFocused(bool focused) {
		m_focused = focused;
		fitButton(size());
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		QWidget::resizeEvent(event);
		fitButton(event->size());
	}

private:
	void fitButton(QSize available) {
		QSize frame = m_focused ? m_sourceRatio : QSize(16, 9);
		frame.scale(available, Qt::KeepAspectRatio);
		QRect bounds(QPoint(), frame);
		bounds.moveCenter(rect().center());
		button.setGeometry(bounds);
	}

	QSize m_sourceRatio;
	bool m_focused = false;
};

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
	: QWidget(parent), m_session(this), m_cameraSession(this), m_screen(this), m_window(this), m_camera(this),
	  m_sources(this), m_sourceLayout(&m_sources), m_video(this), m_cameraVideo(this), m_cameraStatus(this),
	  m_status(this),
	  m_grid(this), m_gridLayout(&m_grid), m_toolbar(this), m_layout(this) {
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
	m_sourceLayout.setContentsMargins(0, 0, 0, 0);
	m_sourceLayout.addWidget(&m_video, 1);
	auto *cameraPane = new QWidget(&m_sources);
	cameraPane->setObjectName(QStringLiteral("CameraPreviewPane"));
	auto *cameraLayout = new QVBoxLayout(cameraPane);
	cameraLayout->setContentsMargins(0, 0, 0, 0);
	cameraLayout->addWidget(&m_cameraStatus);
	cameraLayout->addWidget(&m_cameraVideo, 1);
	m_cameraStatus.setTextFormat(Qt::PlainText);
	m_cameraStatus.setWordWrap(true);
	m_sourceLayout.addWidget(cameraPane, 1);
	cameraPane->hide();
	m_layout.addWidget(&m_sources, 1);
	m_layout.addWidget(&m_grid, 1);
	m_grid.hide();
	m_layout.addWidget(&m_toolbar);
	m_session.setVideoOutput(&m_video);
	m_cameraSession.setVideoOutput(&m_cameraVideo);
#ifdef USE_VIDEO_CODEC
	auto *codec = m_toolbar.addAction(tr("Test VP8 locally"));
	codec->setCheckable(true);
	new CodecPreview(*m_video.videoSink(), *codec, &m_toolbar, 10, 1200000, QSize(1280, 720));
	new CodecPreview(*m_cameraVideo.videoSink(), *codec, &m_toolbar, 15, 300000, QSize(640, 360));
#endif
	m_cameraSession.setObjectName(QStringLiteral("CameraCaptureSession"));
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
		if (m_cameraSession.camera() == &m_camera) {
			stopCamera();
			m_cameraStatus.setText(tr("Preview unavailable: %1").arg(error));
		}
	});
	connect(&m_screen, &QScreenCapture::activeChanged, this, [this](bool active) {
		if (!active && m_session.screenCapture() == &m_screen) {
			showError(tr("Screen capture ended."));
		}
	});
	connect(&m_window, &QWindowCapture::activeChanged, this, [this](bool active) {
		if (!active && m_session.windowCapture() == &m_window) {
			showError(tr("Window capture ended."));
		}
	});
	connect(&m_camera, &QCamera::activeChanged, this, [this](bool active) {
		if (!active && m_cameraSession.camera() == &m_camera) {
			stopCamera();
		}
	});
	hide();
}

VideoPreview::~VideoPreview() {
	stop();
}

void VideoPreview::beginPreview(const QString &source) {
	if (!m_grid.isHidden())
		stop();
	stopDisplay();
	m_video.show();
	m_status.setText(tr("Local preview — not shared: %1").arg(source));
	show();
	emit previewVisible(true);
}

void VideoPreview::showGridDemo() {
	stop();
	m_status.setText(tr("Video grid demo — simulated feeds"));
	if (m_tiles.isEmpty()) {
		const QStringList sources{ tr("Alice · Screen"), tr("Boris · Screen"), tr("Alice · Camera"),
								   tr("Boris · Camera"), tr("Max · Camera"), tr("Sonya · Camera") };
		const QList< QSize > ratios{ QSize(21, 9), QSize(9, 16), QSize(4, 3),
										QSize(16, 9), QSize(16, 9), QSize(16, 9) };
		for (qsizetype index = 0; index < sources.size(); ++index) {
			auto *container = new VideoTile(sources.at(index), ratios.at(index), &m_grid);
			auto *tile = &container->button;
			connect(tile, &QPushButton::clicked, this, [this, tile]() {
				layoutTiles(m_focused == tile ? nullptr : tile);
			});
			m_tiles.append(tile);
		}
	}
	layoutTiles(nullptr);
	m_video.hide();
	m_grid.show();
	show();
	emit previewVisible(true);
}

void VideoPreview::layoutTiles(QPushButton *focused) {
	m_focused = focused;
	while (auto *item = m_gridLayout.takeAt(0))
		delete item;
	m_gridLayout.setRowStretch(0, focused ? 3 : 1);
	m_gridLayout.setRowStretch(1, 1);
	int position = 0;
	if (focused)
		m_gridLayout.addWidget(focused->parentWidget(), 0, 0, 1, static_cast< int >(m_tiles.size()) - 1);
	for (auto *tile : m_tiles) {
		static_cast< VideoTile * >(tile->parentWidget())->setFocused(tile == focused);
		if (tile == focused)
			continue;
		if (focused)
			m_gridLayout.addWidget(tile->parentWidget(), 1, position);
		else
			m_gridLayout.addWidget(tile->parentWidget(), position / 3, position % 3);
		++position;
	}
}

void VideoPreview::stop() {
	if (m_stopping) {
		return;
	}
	m_stopping = true;
	stopCamera();
	m_cameraStatus.parentWidget()->hide();
	stopDisplay();
	hide();
	m_grid.hide();
	m_video.show();
	m_stopping = false;
	emit previewVisible(false);
}

void VideoPreview::hideEvent(QHideEvent *event) {
	QWidget::hideEvent(event);
	stop();
}

void VideoPreview::stopDisplay() {
	m_session.setScreenCapture(nullptr);
	m_session.setWindowCapture(nullptr);
	m_screen.stop();
	m_window.stop();
	m_video.videoSink()->setVideoFrame(QVideoFrame());
}

void VideoPreview::showError(const QString &message) {
	if (!m_grid.isHidden())
		stop();
	stopDisplay();
	m_video.show();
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

void VideoPreview::stopCamera() {
	++m_generation;
	m_cameraSession.setCamera(nullptr);
	m_camera.stop();
	m_cameraVideo.videoSink()->setVideoFrame(QVideoFrame());
}

void VideoPreview::previewCamera() {
	const QList< QCameraDevice > cameras = QMediaDevices::videoInputs();
	QStringList sources;
	for (const QCameraDevice &camera : cameras) {
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(camera.description()));
	}
	if (sources.isEmpty()) {
		QMessageBox::information(this, tr("Preview camera"), tr("No cameras are available."));
		return;
	}
	const int index = selectSource(*this, tr("Preview camera"), sources);
	if (index < 0) {
		return;
	}
	if (!m_grid.isHidden() || isHidden()) {
		stop();
		m_video.hide();
		m_status.setText(tr("Local previews — not shared"));
	}
	stopCamera();
	m_cameraStatus.setText(tr("Local preview — not shared: %1").arg(sources[index]));
	m_cameraStatus.parentWidget()->show();
	show();
	emit previewVisible(true);
	const std::uint64_t generation = m_generation;
	const QCameraDevice camera     = cameras[index];
	QCoreApplication::instance()->requestPermission(QCameraPermission(), this,
													[this, generation, camera](const QPermission &permission) {
														if (generation != m_generation) {
															return;
														}
														if (permission.status() != Qt::PermissionStatus::Granted) {
															m_cameraStatus.setText(tr("Camera permission was denied."));
															return;
														}
														m_camera.setCameraDevice(camera);
														m_cameraSession.setCamera(&m_camera);
														m_camera.start();
													});
}
