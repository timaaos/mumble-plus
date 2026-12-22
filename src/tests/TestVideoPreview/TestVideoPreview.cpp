// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"
#ifdef USE_VIDEO_CODEC
# include "VideoEncoder.h"
#endif
#include "VideoFrameAssembly.h"

#include <QAction>
#include <QMediaCaptureSession>
#include <QPushButton>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>
#include <QtTest>

#include <algorithm>

class TestVideoPreview : public QObject {
	Q_OBJECT
private slots:
#ifdef USE_VIDEO_CODEC
	void previewSinkFeedsEncoder() {
		if (!VideoEncoder::create(16, 16, 10, 1200000))
			QSKIP("FFmpeg does not include libvpx");
		VideoPreview preview;
		preview.show();
		auto *action = preview.findChild< QToolBar * >()->actions().last();
		QVERIFY(action->isCheckable());
		action->setChecked(true);
		QVideoFrame frame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 128);
		frame.unmap();
		preview.findChild< QVideoWidget * >()->videoSink()->setVideoFrame(frame);
		QTRY_VERIFY(action->toolTip().contains(QStringLiteral("Latest VP8 frame")));
	}

	void vp8RoundTripRecoversAtKeyframe() {
		auto encoder = VideoEncoder::create(640, 360, 15, 300000);
		auto decoder = VideoDecoder::create(640, 360);
		auto mismatchedDecoder = VideoDecoder::create(720, 480);
		QVERIFY(encoder && decoder && mismatchedDecoder);
		QVERIFY(!decoder->decode({}));
		std::vector< std::uint8_t > input(640 * 360 * 3 / 2, 128);
		for (int index = 0; index < 12; ++index) {
			const auto packet = encoder->encode(input, index == 7);
			QVERIFY(packet.has_value());
			if (index == 0)
				QVERIFY(!mismatchedDecoder->decode(packet->bytes));
			if (index == 6) {
				decoder->reset();
				continue;
			}
			if (index == 7)
				QVERIFY(packet->keyframe);
			const auto decoded = decoder->decode(packet->bytes);
			QVERIFY(decoded.has_value());
			QCOMPARE(decoded->size(), input.size());
		}
	}
#endif

	void assemblesVideoFramesWithBoundedState() {
		VideoFrameAssembly assembly;
		const QByteArray first(VideoFrameAssembly::FragmentBytes, 'a');
		const QByteArray last("tail");
		QVERIFY(!assembly.add(0, 1, 2, last));
		QVERIFY(!assembly.add(0, 1, 2, last));
		const auto frame = assembly.add(0, 0, 2, first);
		QVERIFY(frame.has_value());
		QCOMPARE(*frame, first + last);
		QVERIFY(!assembly.add(0, 0, 1, last));
		QVERIFY(!assembly.add(1, 0, 2, first));
		QVERIFY(!assembly.add(2, 0, VideoFrameAssembly::MaxFragments + 1, first));
		QVERIFY(!assembly.add(2, 0, 2, last));
		QVERIFY(!assembly.add(2, 1, 2, last));
		QVERIFY(!assembly.add(1, 1, 2, last));
		assembly.discardIncomplete();
		QVERIFY(!assembly.add(2, 0, 2, first));
		const auto recovered = assembly.add(3, 0, 1, last);
		QVERIFY(recovered.has_value());
		QCOMPARE(*recovered, last);
	}

	void gridFocusKeepsOtherFeedsVisible() {
		VideoPreview preview;
		preview.resize(720, 420);
		preview.showGridDemo();
		const auto tiles = preview.findChildren< QPushButton * >();
		QCOMPARE(tiles.size(), 6);
		auto *tile = tiles.first();
		const auto gridWidth = tile->width();
		tile->click();
		QCoreApplication::processEvents();
		QVERIFY(tile->width() > gridWidth);
		for (auto *other : tiles) {
			QVERIFY(other->isVisible());
			if (other == tile)
				QVERIFY(qAbs(9 * other->width() - 21 * other->height()) < 21);
			else
				QVERIFY(qAbs(9 * other->width() - 16 * other->height()) < 16);
		}
		tile->click();
		QCoreApplication::processEvents();
		QCOMPARE(tile->width(), gridWidth);
		auto *portrait = tiles.at(1);
		portrait->click();
		QCoreApplication::processEvents();
		QVERIFY(qAbs(16 * portrait->width() - 9 * portrait->height()) < 16);
		QVERIFY(!preview.findChild< QMediaCaptureSession * >()->camera());
	}

	void startsWithoutCapture() {
		VideoPreview preview;
		QVERIFY(preview.isHidden());
		QVERIFY(!preview.findChild< QCamera * >()->isActive());
		QVERIFY(!preview.findChild< QScreenCapture * >()->isActive());
		QVERIFY(!preview.findChild< QWindowCapture * >()->isActive());
	}

	void hidingClearsFrameAndDetachesSources() {
		VideoPreview preview;
		QMediaCaptureSession *session = preview.findChild< QMediaCaptureSession * >();
		QVideoWidget *video           = preview.findChild< QVideoWidget * >();
		auto *camera = preview.findChild< QMediaCaptureSession * >(QStringLiteral("CameraCaptureSession"));
		camera->setCamera(preview.findChild< QCamera * >());
		QVideoFrame frame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.isValid());
		video->videoSink()->setVideoFrame(frame);
		preview.show();
		QVERIFY(video->videoSink()->videoFrame().isValid());
		preview.hide();
		QVERIFY(!video->videoSink()->videoFrame().isValid());
		QVERIFY(!camera->camera());
		QVERIFY(!session->screenCapture());
		QVERIFY(!session->windowCapture());
		preview.stop();
		QVERIFY(preview.isHidden());
	}

	void displayErrorPreservesCameraSession() {
		VideoPreview preview;
		auto *display = preview.findChild< QMediaCaptureSession * >();
		auto *camera = preview.findChild< QMediaCaptureSession * >(QStringLiteral("CameraCaptureSession"));
		auto *screen = preview.findChild< QScreenCapture * >();
		camera->setCamera(preview.findChild< QCamera * >());
		display->setScreenCapture(screen);
		QVERIFY(QMetaObject::invokeMethod(screen, "errorOccurred", Qt::DirectConnection,
										  Q_ARG(QScreenCapture::Error, QScreenCapture::InternalError),
										  Q_ARG(QString, QStringLiteral("Display disconnected"))));
		QVERIFY(!display->screenCapture());
		QVERIFY(camera->camera());
		preview.stop();
		QVERIFY(!camera->camera());
	}

	void captureErrorReleasesSource() {
		VideoPreview preview;
		QCamera *camera               = preview.findChild< QCamera * >();
		QMediaCaptureSession *session = preview.findChild< QMediaCaptureSession * >(QStringLiteral("CameraCaptureSession"));
		session->setCamera(camera);
		QVERIFY(QMetaObject::invokeMethod(camera, "errorOccurred", Qt::DirectConnection,
										  Q_ARG(QCamera::Error, QCamera::CameraError),
										  Q_ARG(QString, QStringLiteral("Camera disconnected"))));
		QVERIFY(!session->camera());
		QVERIFY(!camera->isActive());
		QVERIFY(preview.isHidden());
		QCOMPARE(preview.findChild< QLabel * >()->textFormat(), Qt::PlainText);
		preview.stop();
		QVERIFY(preview.isHidden());
	}
};

QTEST_MAIN(TestVideoPreview)
#include "TestVideoPreview.moc"
