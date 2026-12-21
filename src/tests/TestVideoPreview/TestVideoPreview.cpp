// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"

#include <QMediaCaptureSession>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>
#include <QtTest>

class TestVideoPreview : public QObject {
	Q_OBJECT
private slots:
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
		session->setCamera(preview.findChild< QCamera * >());
		QVideoFrame frame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.isValid());
		video->videoSink()->setVideoFrame(frame);
		preview.show();
		QVERIFY(video->videoSink()->videoFrame().isValid());
		preview.hide();
		QVERIFY(!video->videoSink()->videoFrame().isValid());
		QVERIFY(!session->camera());
		QVERIFY(!session->screenCapture());
		QVERIFY(!session->windowCapture());
		preview.stop();
		QVERIFY(preview.isHidden());
	}

	void captureErrorReleasesSource() {
		VideoPreview preview;
		QCamera *camera               = preview.findChild< QCamera * >();
		QMediaCaptureSession *session = preview.findChild< QMediaCaptureSession * >();
		session->setCamera(camera);
		QVERIFY(QMetaObject::invokeMethod(camera, "errorOccurred", Qt::DirectConnection,
										  Q_ARG(QCamera::Error, QCamera::CameraError),
										  Q_ARG(QString, QStringLiteral("Camera disconnected"))));
		QVERIFY(!session->camera());
		QVERIFY(!camera->isActive());
		QVERIFY(!preview.isHidden());
		QCOMPARE(preview.findChild< QLabel * >()->textFormat(), Qt::PlainText);
		preview.stop();
		QVERIFY(preview.isHidden());
	}
};

QTEST_MAIN(TestVideoPreview)
#include "TestVideoPreview.moc"
