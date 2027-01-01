// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"
#include "SkinColors.h"
#include <QScopedValueRollback>
#ifdef USE_VIDEO_CODEC
# include "VideoEncoder.h"
# include "ScreenAudioCapture.h"
#endif
#include "VideoFrameAssembly.h"
#include "VideoLimits.h"

#include <QAction>
#include <QContextMenuEvent>
#include <QHelpEvent>
#include <QPropertyAnimation>
#include <QStyle>
#include <QMediaCaptureSession>
#include <QMenu>
#include <QInputDialog>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include <QVideoFrame>
#include <QVideoFrameFormat>
#include <QVideoSink>
#include <QWheelEvent>
#include <QtTest>

#include <algorithm>
#include <random>

class TestVideoPreview : public QObject {
	Q_OBJECT
private slots:
	void restoresDestinationAfterCatalogReset() {
		VideoPreview preview;
		preview.setDestination(1, QStringLiteral("Studio"));
		preview.setSharingAvailable(true);
		const auto destination = preview.accessibleName();
		preview.setSharingAvailable(false);
		QVERIFY(preview.accessibleName() != destination);
		preview.setSharingAvailable(true);
		QCOMPARE(preview.accessibleName(), destination);
		preview.setSharingAvailable(false);
		const auto localOnly = preview.accessibleName();
		preview.setDestination(2, QStringLiteral("Lobby"));
		QCOMPARE(preview.accessibleName(), localOnly);
		preview.setSharingAvailable(true);
		QVERIFY(preview.accessibleName().contains(QStringLiteral("Lobby")));
	}

	void validatesVideoDimensionsBeforeDecoding() {
		QVERIFY(VideoLimits::validSize(1280, 720));
		QVERIFY(!VideoLimits::validSize(1280, 720, true));
		QVERIFY(!VideoLimits::validSize(3840, 2160));
		QVERIFY(!VideoLimits::validSize(639, 360));
		const std::uint8_t keyframe[] = { 0, 0, 0, 0x9d, 0x01, 0x2a, 0x80, 0x02, 0x68, 0x01 };
		QVERIFY(VideoLimits::matchesFrameSize(keyframe, 640, 360));
		QVERIFY(!VideoLimits::matchesFrameSize(keyframe, 1280, 720));
		QVERIFY(!VideoLimits::matchesFrameSize(std::span(keyframe).first(9), 640, 360));
	}

	void bitrateRecoversInBoundedSteps() {
		VideoLimits::Bitrate rate(1200000);
		rate.reduce();
		QCOMPARE(rate.current(), 600000);
		QVERIFY(rate.reduce());
		QVERIFY(!rate.reduce());
		QCOMPARE(rate.current(), 300000);
		QVERIFY(rate.restore());
		QCOMPARE(rate.current(), 600000);
		QVERIFY(rate.restore());
		QVERIFY(!rate.restore());
		QCOMPARE(rate.current(), 1200000);
		rate.reduce();
		rate.reset(480000);
		QCOMPARE(rate.current(), 480000);
	}

	void stalledStreamReturnsToWaitingLabel() {
		VideoPreview preview;
		auto *video = preview.addRemoteVideo(QStringLiteral("Screen"));
		const auto buttons = video->parentWidget()->findChildren< QToolButton * >();
		auto label = std::find_if(buttons.begin(), buttons.end(), [](const QToolButton *button) {
			return button->text().contains(QStringLiteral("Screen"));
		});
		QVERIFY(label != buttons.end());
		const auto waiting = (*label)->text();
		QVideoFrame frame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888));
		video->videoSink()->setVideoFrame(frame);
		QCOMPARE((*label)->text(), QStringLiteral("Screen"));
		video->videoSink()->setVideoFrame({});
		QCOMPARE((*label)->text(), waiting);
	}

	void compactChatPreservesPlaybackDuringGracePeriod() {
		VideoPreview preview;
		auto *video = preview.addRemoteVideo(QStringLiteral("Screen"));
		QSignalSpy stopped(&preview, &VideoPreview::remotePlaybackStopped);
		preview.setPanelSuspended(true);
		QVERIFY(preview.isHidden());
		preview.setPanelSuspended(false);
		QVERIFY(video->isVisible());
		QCOMPARE(stopped.size(), 0);
		preview.setPanelSuspended(true);
		QVERIFY(QTest::qWaitFor([&]() { return stopped.size() == 1; }));
		preview.setPanelSuspended(false);
		QVERIFY(preview.isHidden());
	}

	void tcpPlaybackKeepsOnlyOneSubscription() {
		VideoPreview preview;
		QAction first(QStringLiteral("Screen"));
		QAction second(QStringLiteral("Camera"));
		first.setCheckable(true);
		second.setCheckable(true);
		preview.addStreamOffer(&first);
		preview.addStreamOffer(&second);
		first.setChecked(true);
		second.setChecked(true);
		preview.setTcpTransport(true);
		QVERIFY(first.isChecked());
		QVERIFY(!second.isChecked());
		second.setChecked(true);
		QVERIFY(!first.isChecked());
		QVERIFY(second.isChecked());
		preview.setTcpTransport(false);
		first.setChecked(true);
		QVERIFY(first.isChecked() && second.isChecked());
	}

	void streamNamesPreserveLiteralAmpersands() {
		VideoPreview preview;
		QAction offer(QStringLiteral("A && B · Screen"));
		offer.setCheckable(true);
		preview.addStreamOffer(&offer);
		preview.showStreamOffers();
		const auto buttons = preview.findChildren< QToolButton * >();
		const auto button = std::find_if(buttons.begin(), buttons.end(), [](const QToolButton *candidate) {
			return candidate->toolTip().contains(QStringLiteral("A & B · Screen"));
		});
		QVERIFY(button != buttons.end());
		QCOMPARE((*button)->accessibleName(), (*button)->toolTip());
		(*button)->click();
		QVERIFY(offer.isChecked());
	}

	void participantTilesDoNotSubscribeOrReplaceOffers() {
		VideoPreview preview;
		QAction offer(QStringLiteral("Screen"));
		offer.setCheckable(true);
		preview.setParticipants({ 1, 2 });
		preview.updateParticipant(1, QStringLiteral("A & B"), {});
		preview.showStreamOffers();
		QVERIFY(!preview.isHidden());
		auto tiles = [&preview]() { return preview.findChildren< QToolButton * >(QStringLiteral("participantTile")); };
		QCOMPARE(tiles().size(), 2);
		preview.addStreamOffer(&offer);
		preview.setParticipants({ 1 });
		QCOMPARE(tiles().size(), 1);
		QCOMPARE(tiles().first()->accessibleName(), QStringLiteral("A & B"));
		preview.setParticipants({});
		QVERIFY(tiles().isEmpty());
		QVERIFY(!preview.isHidden());
		QVERIFY(!offer.isChecked());
	}

	void speechPulseLeavesGapAndKeepsCaptionStill() {
		VideoPreview preview;
		preview.setParticipants({ 7 });
		QPixmap avatar(128, 128);
		avatar.fill(Qt::magenta);
		preview.updateParticipant(7, QStringLiteral("Alice"), QIcon(avatar));
		auto *tile = preview.findChild< QToolButton * >(QStringLiteral("participantTile"));
		QVERIFY(tile);
		tile->setFixedSize(396, 226);
		auto renderTile = [tile]() { return tile->grab().toImage().scaled(tile->size()); };
		const auto idle = renderTile();
		for (int i = 0; i < 20; ++i)
			preview.setSpeechLevel(7, 1);
		const auto speaking = renderTile();
		QCOMPARE(speaking.pixelColor(tile->width() / 2, 1), idle.pixelColor(tile->width() / 2, 1));
		const int y = tile->height() / 2;
		int x = tile->width() / 2;
		while (x > 0 && idle.pixelColor(x, y) == QColor(Qt::magenta))
			--x;
		QVERIFY(tile->width() / 2 - x > 60);
		QCOMPARE(speaking.pixelColor(x - 1, y), QColor(Qt::magenta));
		while (x > 0 && speaking.pixelColor(x, y) == QColor(Qt::magenta))
			--x;
		QCOMPARE(speaking.pixelColor(x - 2, y), idle.pixelColor(x - 2, y));
		QVERIFY(speaking.pixelColor(x - 18, y) != idle.pixelColor(x - 18, y));
		const QRect caption(0, tile->height() - tile->fontMetrics().height() - 4, tile->width(),
							tile->fontMetrics().height() + 4);
		QCOMPARE(speaking.copy(caption), idle.copy(caption));
		for (int i = 0; i < 8; ++i)
			preview.setSpeechLevel(7, 1);
		const auto later = renderTile();
		QVERIFY(later != speaking);
		QCOMPARE(later.copy(caption), idle.copy(caption));
	}

	void speechLevelDecaysAndClears() {
		VideoPreview preview;
		preview.setParticipants({ 7 });
		QVERIFY(!preview.setSpeechLevel(8, 1));
		QVERIFY(preview.setSpeechLevel(7, 1));
		QVERIFY(preview.setSpeechLevel(7, 0));
		for (int i = 0; i < 45; ++i)
			preview.setSpeechLevel(7, 0);
		QVERIFY(!preview.setSpeechLevel(7, 0));
		preview.setParticipants({});
		QVERIFY(!preview.setSpeechLevel(7, 1));
	}

	void participantGridMovesAndRetargets() {
		VideoPreview preview;
		preview.resize(800, 560);
		preview.setParticipants({ 1 });
		preview.showStreamOffers();
		QVERIFY(QTest::qWaitForWindowExposed(&preview));
		auto *first = preview.findChild<QToolButton *>(QStringLiteral("participantTile"));
		QVERIFY(first);
		QTRY_VERIFY(qAbs(first->width() * 9 - first->height() * 16) <= 16);
		QTRY_VERIFY(!first->findChild<QPropertyAnimation *>(QStringLiteral("gridMove")));
		const auto original = first->geometry();
		preview.setParticipants({ 1, 2 });
		auto tiles = preview.findChildren<QToolButton *>(QStringLiteral("participantTile"));
		tiles.removeAll(first);
		QCOMPARE(tiles.size(), 1);
		auto *second = tiles.first();
		if (preview.style()->styleHint(QStyle::SH_Widget_Animate)) {
			QVERIFY(second->graphicsEffect());
			auto *move = first->findChild<QPropertyAnimation *>(QStringLiteral("gridMove"));
			QVERIFY(move);
			const QRect target = move->endValue().toRect();
			QVERIFY(target != original);
			move->setCurrentTime(60);
			QVERIFY(first->geometry() != original && first->geometry() != target);
			const auto intermediate = first->geometry();
			preview.setParticipants({ 1 });
			QCOMPARE(first->geometry(), intermediate);
			QVERIFY(preview.findChild<QLabel *>(QStringLiteral("departingTile")));
		} else {
			preview.setParticipants({ 1 });
		}
		QTRY_COMPARE(first->geometry(), original);
		QTRY_VERIFY(!preview.findChild<QLabel *>(QStringLiteral("departingTile")));
		preview.setParticipants({ 1, 2 });
		QTRY_VERIFY(!first->findChild<QPropertyAnimation *>(QStringLiteral("gridMove")));
		for (auto *tile : preview.findChildren<QToolButton *>(QStringLiteral("participantTile")))
			QTRY_VERIFY(!tile->graphicsEffect());
	}

	void participantFocusAndProfileActions() {
		VideoPreview preview;
		preview.resize(800, 540);
		preview.setParticipants({ 42 });
		preview.updateParticipant(42, QStringLiteral("River"), {});
		preview.showStreamOffers();
		auto *tile = preview.findChild< QToolButton * >(QStringLiteral("participantTile"));
		QVERIFY(tile);
		auto *screen = preview.addRemoteVideo(QStringLiteral("Screen"));
		QCoreApplication::processEvents();
		const QPoint pos = tile->rect().center();
		const QPoint global = tile->mapToGlobal(pos);
		QSignalSpy hover(&preview, &VideoPreview::participantHovered);
		QHelpEvent help(QEvent::ToolTip, pos, global);
		QApplication::sendEvent(tile, &help);
		QCOMPARE(hover.size(), 1);
		QCOMPARE(hover.first().at(0).toUInt(), 42u);
		QCOMPARE(hover.first().at(2).toPoint(), global);
		QSignalSpy menu(&preview, &VideoPreview::participantMenuRequested);
		QContextMenuEvent context(QContextMenuEvent::Mouse, pos, global);
		QApplication::sendEvent(tile, &context);
		QCOMPARE(menu.size(), 1);
		QCOMPARE(menu.first().at(0).toUInt(), 42u);
		QCOMPARE(menu.first().at(1).toPoint(), global);
		QVERIFY(!tile->isChecked());
		QTest::mouseClick(tile, Qt::LeftButton);
		QCoreApplication::processEvents();
		QVERIFY(tile->isChecked() && !screen->isVisible());
		preview.setParticipants({ 42, 55 });
		QTest::keyClick(tile, Qt::Key_Space);
		QCoreApplication::processEvents();
		QVERIFY(!tile->isChecked() && screen->isVisible());
		QTest::mouseClick(tile, Qt::LeftButton);
		preview.setParticipants({ 55 });
		QCoreApplication::processEvents();
		QVERIFY(screen->isVisible());
		QVERIFY(preview.findChild< QToolButton * >(QStringLiteral("participantTile"))->isVisible());
	}

	void participantGridCentersWidescreenTilesAndAvatar() {
		VideoPreview preview;
		preview.resize(900, 640);
		preview.setDestination(0, QStringLiteral("Root"));
		preview.setSharingAvailable(true);
		preview.setParticipants({ 1, 2 });
		QPixmap avatar(128, 128);
		avatar.fill(Qt::magenta);
		preview.updateParticipant(1, QStringLiteral("Alice"), QIcon(avatar));
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		const auto tiles = preview.findChildren< QToolButton * >(QStringLiteral("participantTile"));
		QCOMPARE(tiles.size(), 2);
		for (auto *tile : tiles) {
			QVERIFY(QTest::qWaitFor([&]() { return qAbs(tile->width() * 9 - tile->height() * 16) <= 16; }));
			if (tile->accessibleName() == QStringLiteral("Alice")) {
				const auto image = tile->grab().toImage();
				QCOMPARE(image.pixelColor(image.rect().center()), QColor(Qt::magenta));
			}
		}
	}

	void desktopFoldPausesAndResumesWithoutRemovingParticipants() {
		VideoPreview preview;
		QAction camera(QStringLiteral("Camera"));
		camera.setCheckable(true);
		preview.setParticipants({ 1 });
		preview.addStreamOffer(&camera);
		preview.showStreamOffers();
		QVERIFY(QTest::qWaitFor([&]() { return camera.isChecked(); }));
		preview.setGridFolded(true);
		QVERIFY(QTest::qWaitFor([&]() { return !camera.isChecked(); }));
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		QVERIFY(!camera.isChecked());
		QVERIFY(preview.hasParticipant(1));
		QVERIFY(!preview.isHidden());
		preview.setGridFolded(false);
		QVERIFY(QTest::qWaitFor([&]() { return camera.isChecked(); }));
	}

	void tallPanelStacksScreenAndAvatar() {
		VideoPreview preview;
		preview.resize(420, 620);
		QAction screen(QStringLiteral("Screen"));
		preview.setParticipants({ 1 });
		preview.addStreamOffer(&screen, false);
		preview.showStreamOffers();
		auto *avatar = preview.findChild< QToolButton * >(QStringLiteral("participantTile"));
		auto *offer = preview.findChild< QToolButton * >(QStringLiteral("streamOffer"));
		QVERIFY(QTest::qWaitFor([&]() { return offer->width() > 360; }));
		QVERIFY(QTest::qWaitFor([&]() { return qAbs(offer->width() * 9 - offer->height() * 16) <= 16; }));
		QCOMPARE(avatar->width(), offer->width());
		QVERIFY(avatar->y() > offer->y());
	}

	void visibleStreamsStartAutomaticallyAndRespectManualStop() {
		VideoPreview preview;
		QAction first(QStringLiteral("Screen"));
		QAction second(QStringLiteral("Camera"));
		first.setCheckable(true);
		second.setCheckable(true);
		preview.addStreamOffer(&first);
		preview.setPanelSuspended(true);
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		QVERIFY(!first.isChecked());
		preview.setPanelSuspended(false);
		preview.showStreamOffers();
		QVERIFY(QTest::qWaitFor([&]() { return first.isChecked(); }));
		preview.addStreamOffer(&second);
		preview.showStreamOffers();
		QVERIFY(QTest::qWaitFor([&]() { return second.isChecked(); }));
		first.setChecked(false);
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		QVERIFY(!first.isChecked());
		QVERIFY(second.isChecked());
	}

	void stalledBackgroundStreamRequiresExplicitRetry() {
		VideoPreview preview;
		QAction first(QStringLiteral("Alice"));
		QAction second(QStringLiteral("Bob"));
		for (auto *action : { &first, &second }) {
			action->setCheckable(true);
			preview.addStreamOffer(action);
			action->setChecked(true);
		}
		auto *primary = preview.addRemoteVideo(first.text(), &first);
		auto *secondary = preview.addRemoteVideo(second.text(), &second);
		QTest::mouseClick(primary, Qt::LeftButton);
		QVERIFY(!preview.pauseStalledVideo(primary));
		QVERIFY(preview.pauseStalledVideo(secondary));
		preview.removeRemoteVideo(secondary);
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		QVERIFY(first.isChecked());
		QVERIFY(!second.isChecked());
		QVERIFY(!preview.pauseStalledVideo(primary));
		QTest::mouseClick(primary, Qt::LeftButton);
		QCoreApplication::processEvents();
		for (auto *tile : preview.findChildren< QToolButton * >(QStringLiteral("streamOffer"))) {
			if (tile->isVisible()) {
				QVERIFY(tile->accessibleName().contains(QStringLiteral("Connection interrupted")));
				tile->click();
			}
		}
		QVERIFY(second.isChecked());
	}

	void automaticPlaybackRespectsTransportLimit() {
		VideoPreview preview;
		QAction first(QStringLiteral("Screen"));
		QAction second(QStringLiteral("Camera"));
		first.setCheckable(true);
		second.setCheckable(true);
		preview.setTcpTransport(true);
		preview.addStreamOffer(&first);
		preview.addStreamOffer(&second);
		preview.showStreamOffers();
		QVERIFY(QTest::qWaitFor([&]() { return first.isChecked(); }));
		QVERIFY(!second.isChecked());
		preview.setTcpTransport(false);
		QVERIFY(QTest::qWaitFor([&]() { return second.isChecked(); }));
	}

	void screenOfferCanBeViewedAndHidden() {
		VideoPreview preview;
		QAction offer(QStringLiteral("Alice"));
		offer.setCheckable(true);
		QByteArray pixels(VideoLimits::PreviewBytes, 0);
		for (qsizetype i = 0; i < pixels.size(); i += 3)
			pixels[i] = static_cast< char >(255);
		preview.addStreamOffer(&offer, false, pixels);
		pixels.fill(0);
		preview.showStreamOffers();
		QCoreApplication::processEvents();
		QVERIFY(!offer.isChecked());
		auto *tile = preview.findChild< QToolButton * >(QStringLiteral("streamOffer"));
		QVERIFY(tile);
		const auto color = tile->grab().toImage().pixelColor(20, 20);
		QVERIFY(color.red() > color.blue() + 50);
		tile->click();
		QVERIFY(offer.isChecked());
		auto *video = preview.addRemoteVideo(QStringLiteral("Alice"), &offer);
		auto *hide = video->parentWidget()->findChild< QToolButton * >(QStringLiteral("hideStream"));
		QVERIFY(hide);
		hide->click();
		preview.removeRemoteVideo(video);
		QCoreApplication::processEvents();
		QVERIFY(!offer.isChecked());
		QVERIFY(tile->isVisible());
	}

	void localPopOutReturnsOnCloseAndStop() {
		VideoPreview preview;
		preview.resize(800, 560);
		preview.show();
		for (const auto &name : { QStringLiteral("DisplayPreviewPane"), QStringLiteral("CameraPreviewPane") }) {
			auto *pane = preview.findChild<QWidget *>(name);
			QVERIFY(pane);
			pane->show();
			auto *pop = pane->findChild<QToolButton *>(QStringLiteral("popOut"));
			QVERIFY(pop);
			pop->click();
			QVERIFY(pane->isWindow());
			QVERIFY(pane->isVisible());
			pane->close();
			QVERIFY(!pane->isWindow());
			pop->click();
			preview.stop();
			QVERIFY(!pane->isWindow());
			QVERIFY(!pane->isVisible());
			preview.show();
		}
	}

	void popOutSurvivesFoldAndReturnsOnClose() {
		VideoPreview preview;
		auto *video = preview.addRemoteVideo(QStringLiteral("Alice"));
		auto *pane = video->parentWidget();
		auto *pop = pane->findChild< QToolButton * >(QStringLiteral("popOut"));
		auto *full = pane->findChild< QToolButton * >(QStringLiteral("fullscreen"));
		QVERIFY(pop && full);
		pop->click();
		QVERIFY(pane->isWindow());
		full->click();
		QVERIFY(pane->isFullScreen());
		QTest::keyClick(pane, Qt::Key_Escape);
		QVERIFY(QTest::qWaitFor([&]() { return !pane->isFullScreen(); }));
		preview.setPanelSuspended(true);
		QTest::qWait(600);
		QVERIFY(pane->isVisible());
		preview.setPanelSuspended(false);
		pane->close();
		QVERIFY(!pane->isWindow());
		QVERIFY(video->isVisible());
	}

	void stopSharingPreservesRemotePlayback() {
		VideoPreview preview;
		auto *remote = preview.addRemoteVideo(QStringLiteral("Remote camera"));
		QSignalSpy stopped(&preview, &VideoPreview::remotePlaybackStopped);
		preview.stopSharing();
		QVERIFY(remote->isVisible());
		QCOMPARE(stopped.size(), 0);
	}

	void localAndRemoteFeedsShareFocus() {
		VideoPreview preview;
		preview.resize(800, 560);
		auto *local = preview.findChild< VideoSurface * >();
		preview.show();
		auto *remote = preview.addRemoteVideo(QStringLiteral("Camera"));
		QCoreApplication::processEvents();
		QVERIFY(local->isVisible() && remote->isVisible());
		QTRY_VERIFY(!preview.findChild<QPropertyAnimation *>(QStringLiteral("gridMove")));
		const auto width = local->width();
		QTest::mouseClick(local, Qt::LeftButton);
		QCoreApplication::processEvents();
		QTRY_VERIFY(local->width() > width);
		QVERIFY(!remote->isVisible());
		QTest::mouseClick(local, Qt::LeftButton);
		QCoreApplication::processEvents();
		QVERIFY(remote->isVisible());
		QTest::mouseClick(remote, Qt::LeftButton);
		QCoreApplication::processEvents();
		QTRY_VERIFY(remote->width() > width);
		preview.removeRemoteVideo(remote);
		QVERIFY(local->isVisible());
	}

	void compactGridKeepsControlsAccessible() {
		VideoPreview preview;
		preview.resize(320, 220);
		QList< VideoSurface * > videos;
		for (int i = 0; i < 16; ++i)
			videos.append(preview.addRemoteVideo(QStringLiteral("Camera %1").arg(i)));
		QCoreApplication::processEvents();
		auto *scroll = preview.findChild< QScrollArea * >();
		QVERIFY(scroll && scroll->verticalScrollBar()->maximum() > 0);
		QVERIFY(videos.first()->width() >= 100);
		scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
		auto *label = videos.last()->parentWidget()->findChild< QToolButton * >();
		QVERIFY(label && !label->icon().isNull());
		QVERIFY(scroll->viewport()->rect().contains(label->mapTo(scroll->viewport(), label->rect().center())));
		QTest::mouseClick(videos.last(), Qt::LeftButton);
		QCoreApplication::processEvents();
		QCOMPARE(scroll->verticalScrollBar()->value(), 0);
		QVERIFY(videos.last()->isVisible());
		for (int i = 0; i < videos.size() - 1; ++i)
			QVERIFY(!videos[i]->isVisible());
		QTest::mouseClick(videos.last(), Qt::LeftButton);
		QCoreApplication::processEvents();
		for (auto *video : videos) {
			QVERIFY(video->isVisible());
			QCOMPARE(video->parentWidget()->parentWidget(), scroll->widget());
		}
		scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
		QVERIFY(scroll->viewport()->rect().contains(label->mapTo(scroll->viewport(), label->rect().center())));
	}

	void videoSurfaceCoalescesRapidFrames() {
		VideoSurface surface(nullptr);
		surface.resize(320, 180);
		surface.show();
		QVideoFrame frame(QVideoFrameFormat(QSize(1280, 720), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 255);
		frame.unmap();
		QVideoFrame dark(frame.surfaceFormat());
		QVERIFY(dark.map(QVideoFrame::WriteOnly));
		std::fill_n(dark.bits(0), dark.mappedBytes(0), 0);
		dark.unmap();
		QSignalSpy changes(surface.videoSink(), &QVideoSink::videoFrameChanged);
		for (int i = 0; i < 120; ++i)
			surface.videoSink()->setVideoFrame(i % 2 ? frame : dark);
		QCOMPARE(changes.size(), 120);
		QVERIFY(QTest::qWaitFor([&]() { return surface.grab().toImage().pixelColor(160, 90) == QColor(Qt::white); }));
		surface.videoSink()->setVideoFrame({});
		QTest::qWait(80);
		QCOMPARE(surface.grab().toImage().pixelColor(160, 90), QColor(Qt::black));
	}

	void videoSurfaceDisplaysLatestFrameAndClearsOnStop() {
		VideoSurface surface(nullptr);
		surface.resize(200, 120);
		surface.show();
		QVideoFrame frame(QVideoFrameFormat(QSize(64, 32), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 255);
		frame.unmap();
		surface.videoSink()->setVideoFrame(frame);
		QVERIFY(QTest::qWaitFor([&]() { return surface.grab().toImage().pixelColor(100, 60) == QColor(Qt::white); }));
		QCOMPARE(surface.grab().toImage().pixelColor(100, 2), QColor(Qt::black));
		surface.videoSink()->setVideoFrame({});
		QCOMPARE(surface.grab().toImage().pixelColor(100, 60), QColor(Qt::black));
	}

	void remoteTileShowsWaitingUntilFirstFrame() {
		VideoPreview preview;
		auto *video = preview.addRemoteVideo(QStringLiteral("Camera"));
		auto *label = video->parentWidget()->findChild< QToolButton * >();
		QVERIFY(label);
		QVERIFY(label->text().contains(QStringLiteral("Waiting")));
		video->videoSink()->setVideoFrame(QVideoFrame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888)));
		QCOMPARE(label->text(), QStringLiteral("Camera"));
		QVERIFY(video->parentWidget()->windowTitle().contains(QStringLiteral("16 × 16")));
	}

	void cameraTilesFillGridAndRevealFullFrameOnFocus() {
		VideoPreview preview;
		auto *camera = preview.addRemoteVideo(QStringLiteral("Camera"), nullptr, true);
		QCOMPARE(camera->aspectRatioMode(), Qt::KeepAspectRatio);
		auto *screen = preview.addRemoteVideo(QStringLiteral("Screen"));
		QCOMPARE(camera->aspectRatioMode(), Qt::KeepAspectRatioByExpanding);
		QCOMPARE(screen->aspectRatioMode(), Qt::KeepAspectRatio);
		QTest::mouseClick(camera, Qt::LeftButton);
		QCOMPARE(camera->aspectRatioMode(), Qt::KeepAspectRatio);
		QTest::mouseClick(camera, Qt::LeftButton);
		QCOMPARE(camera->aspectRatioMode(), Qt::KeepAspectRatioByExpanding);
		preview.removeRemoteVideo(screen);
		QCOMPARE(camera->aspectRatioMode(), Qt::KeepAspectRatio);
	}

	void remoteGridFocusAndRemoval() {
		VideoPreview preview;
		preview.resize(800, 560);
		auto *first = preview.addRemoteVideo(QStringLiteral("Camera"));
		auto *second = preview.addRemoteVideo(QStringLiteral("Screen"));
		auto *third = preview.addRemoteVideo(QStringLiteral("Window"));
		QCoreApplication::processEvents();
		QTRY_VERIFY(!preview.findChild<QPropertyAnimation *>(QStringLiteral("gridMove")));
		const auto gridWidth = first->width();
		QVERIFY(gridWidth > 0);
		QTest::mouseClick(first, Qt::LeftButton);
		QCoreApplication::processEvents();
		QTRY_VERIFY(first->width() > gridWidth);
		QVERIFY(!second->isVisible() && !third->isVisible());
		preview.setParticipants({ 42 });
		auto *participant = preview.findChild< QWidget * >(QStringLiteral("participantTile"));
		QVERIFY(participant && !participant->isVisible());
		QVERIFY(first->parentWidget()->findChild< QToolButton * >(QStringLiteral("popOut")));
		preview.removeRemoteVideo(first);
		QVERIFY(!first->isVisible());
		QCoreApplication::processEvents();
		QVERIFY(participant->isVisible());
		preview.setParticipants({});
		QCoreApplication::processEvents();
		QVERIFY(second->isVisible() && third->isVisible());
		QTRY_COMPARE(second->height(), third->height());
		QTRY_COMPARE(second->width(), third->width());
		preview.removeRemoteVideo(second);
		preview.removeRemoteVideo(third);
		QVERIFY(preview.isHidden());
	}

	void latePublicationApprovalIsRevoked() {
		VideoPreview preview;
		QSignalSpy stopped(&preview, &VideoPreview::publishStopped);
		preview.setSharingAvailable(false);
		preview.acknowledgeShare(7, 29);
		QCOMPARE(stopped.size(), 1);
		QCOMPARE(stopped.first().first().toUInt(), 29u);
		QVERIFY(preview.endShare(29).isEmpty());
		QCOMPARE(stopped.size(), 1);
	}

#ifdef USE_VIDEO_CODEC
	void cameraAndScreenShareIndependently() {
		VideoPreview preview;
		preview.setDestination(9, QStringLiteral("Studio"));
		preview.setSharingAvailable(true);
		preview.show();
		auto *screen = preview.findChild< QAction * >(QStringLiteral("shareScreen"));
		auto *camera = preview.findChild< QAction * >(QStringLiteral("shareCamera"));
		QVERIFY(screen && camera);
		const auto initialLabel = preview.screenAction()->text();
		auto *cameraSession = preview.findChild< QMediaCaptureSession * >(QStringLiteral("CameraCaptureSession"));
		auto *displaySession = preview.findChild< QMediaCaptureSession * >();
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		QSignalSpy sent(&preview, &VideoPreview::encodedFrame);
		QSignalSpy stopped(&preview, &VideoPreview::publishStopped);
		QVideoFrame frame(QVideoFrameFormat(QSize(640, 360), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 128);
		frame.unmap();
		displaySession->videoSink()->setVideoFrame(frame);
		cameraSession->videoSink()->setVideoFrame(frame);
		screen->setChecked(true);
		camera->setChecked(true);
		QVERIFY(preview.screenAction()->text() != initialLabel);
		QVERIFY(preview.cameraAction()->isChecked() && preview.screenAction()->isChecked());
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 2; }));
		QVERIFY(requested.first().at(0).toBool() != requested.last().at(0).toBool());
		for (const auto &request : requested) {
			const unsigned int id = request.at(0).toBool() ? 42 : 43;
			QCOMPARE(request.at(4).toByteArray().size(), id == 42 ? 0 : VideoLimits::PreviewBytes);
			preview.acknowledgeShare(request.at(2).toUInt(), id);
			preview.updateViewers(id, 1, true);
		}
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 2; }));
		QVERIFY(sent.first().at(0) != sent.last().at(0));
		QVERIFY(!preview.endShare(42).isEmpty());
		QVERIFY(preview.endShare(42).isEmpty());
		QVERIFY(!camera->isChecked());
		QVERIFY(!cameraSession->videoSink()->videoFrame().isValid());
		QVERIFY(screen->isChecked());
		QVERIFY(preview.isSharing());
		QCOMPARE(stopped.size(), 0);
		preview.updateViewers(43, 1, true);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 3; }));
		QCOMPARE(sent.last().at(0).toUInt(), 43u);
		preview.setDestination(10, QStringLiteral("Lobby"));
		QVERIFY(!preview.isSharing());
		QCOMPARE(stopped.size(), 1);
		QCOMPARE(stopped.first().at(0).toUInt(), 43u);
		QCOMPARE(preview.screenAction()->text(), initialLabel);
	}

	void oversizedScreenRetriesBeforeAnnouncement() {
		VideoPreview preview;
		preview.setDestination(9, QStringLiteral("Studio"));
		preview.setSharingAvailable(true);
		preview.show();
		auto *share = preview.findChild< QAction * >(QStringLiteral("shareScreen"));
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		QSignalSpy sent(&preview, &VideoPreview::encodedFrame);
		QVideoFrame frame(QVideoFrameFormat(QSize(1280, 720), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::mt19937 noise(42);
		std::generate_n(frame.bits(0), frame.mappedBytes(0), [&noise]() {
			return static_cast< unsigned char >(noise());
		});
		frame.unmap();
		preview.findChild< VideoSurface * >()->videoSink()->setVideoFrame(frame);
		share->setChecked(true);
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 1; }));
		const QSize size = requested.first().at(1).toSize();
		QCOMPARE(requested.first().at(4).toByteArray().size(), VideoLimits::PreviewBytes);
		QVERIFY(size.width() < 1280);
		QCOMPARE(size.width() * 9, size.height() * 16);
		preview.acknowledgeShare(requested.first().at(2).toUInt(), 42);
		preview.updateViewers(42, 1, true);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 1; }));
		const auto bytes = sent.first().at(3).toByteArray();
		QVERIFY(VideoLimits::fitsBurst(static_cast< std::size_t >(bytes.size()), false));
		QVERIFY(preview.isSharing());
	}

	void resizeLiveShareAfterCaptureGap() {
		VideoPreview preview;
		preview.setDestination(9, QStringLiteral("Studio"));
		preview.setSharingAvailable(true);
		preview.show();
		auto *sink = preview.findChild< VideoSurface * >()->videoSink();
		auto *share = preview.findChild< QAction * >(QStringLiteral("shareScreen"));
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		QSignalSpy sent(&preview, &VideoPreview::encodedFrame);
		QSignalSpy stopped(&preview, &VideoPreview::publishStopped);
		QVideoFrame initial(QVideoFrameFormat(QSize(1280, 720), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(initial.map(QVideoFrame::WriteOnly));
		std::fill_n(initial.bits(0), initial.mappedBytes(0), 0);
		initial.unmap();
		sink->setVideoFrame(initial);
		share->setChecked(true);
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 1; }));
		preview.acknowledgeShare(requested.first().at(2).toUInt(), 42);
		preview.updateViewers(42, 1, true);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 1; }));
		sink->setVideoFrame({});
		QTest::qWait(1800);
		QVERIFY(preview.isSharing());
		QVideoFrame resized(QVideoFrameFormat(QSize(1333, 753), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(resized.map(QVideoFrame::WriteOnly));
		std::mt19937 noise(42);
		std::generate_n(resized.bits(0), resized.mappedBytes(0), [&noise]() {
			return static_cast< unsigned char >(noise());
		});
		resized.unmap();
		sink->setVideoFrame(resized);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 2; }));
		QVERIFY(sent.last().at(2).toBool());
		auto decoder = VideoDecoder::create(1280, 720);
		QVERIFY(decoder);
		const auto bytes = sent.last().at(3).toByteArray();
		QVERIFY(decoder->decode(std::span(reinterpret_cast< const std::uint8_t * >(bytes.constData()),
										 static_cast< std::size_t >(bytes.size()))));
		sink->setVideoFrame(initial);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 3; }));
		QCOMPARE(sent.last().at(0).toUInt(), 42u);
		QCOMPARE(requested.size(), 1);
		QCOMPARE(stopped.size(), 0);
	}

	void shareStaticScreenOnlyAfterApprovalAndSubscription() {
		VideoPreview preview;
		preview.setDestination(9, QStringLiteral("Studio"));
		preview.setSharingAvailable(true);
		preview.show();
		auto *share = preview.findChild< QAction * >(QStringLiteral("shareScreen"));
		QVERIFY(share->isCheckable());
		QVERIFY(!share->isEnabled());
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		QSignalSpy sent(&preview, &VideoPreview::encodedFrame);
		QSignalSpy stopped(&preview, &VideoPreview::publishStopped);
		QVideoFrame frame(QVideoFrameFormat(QSize(640, 360), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 128);
		frame.unmap();
		preview.findChild< VideoSurface * >()->videoSink()->setVideoFrame(frame);
		QVERIFY(share->isEnabled());
		share->setChecked(true);
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 1; }));
		QCOMPARE(requested.first().at(3).toUInt(), 9u);
		QCOMPARE(sent.size(), 0);
		const auto request = requested.first().at(2).toUInt();
		preview.rejectShare(request);
		QVERIFY(!preview.isSharing());
		QVERIFY(!preview.findChild< VideoSurface * >()->videoSink()->videoFrame().isValid());
		preview.findChild< VideoSurface * >()->videoSink()->setVideoFrame(frame);
		share->setChecked(true);
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 2; }));
		preview.rejectShare(request);
		QVERIFY(preview.isSharing());
		const auto retry = requested.last().at(2).toUInt();
		preview.acknowledgeShare(retry, 42);
		preview.rejectShare(retry);
		QVERIFY(preview.isSharing());
		QCOMPARE(sent.size(), 0);
		QSignalSpy transport(&preview, &VideoPreview::transportChanged);
		preview.updateViewers(42, 1, true, true);
		QCOMPARE(transport.size(), 1);
		QVERIFY(!transport.first().at(0).toBool());
		QVERIFY(transport.first().at(1).toBool());
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 1; }));
		QCOMPARE(sent.first().at(0).toUInt(), 42u);
		QVERIFY(sent.first().at(2).toBool());
		QVERIFY(!sent.first().at(3).toByteArray().isEmpty());
		QVideoFrame portrait(QVideoFrameFormat(QSize(180, 320), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(portrait.map(QVideoFrame::WriteOnly));
		std::fill_n(portrait.bits(0), portrait.mappedBytes(0), 200);
		portrait.unmap();
		auto *sink = preview.findChild< VideoSurface * >()->videoSink();
		sink->setVideoFrame({});
		QVERIFY(preview.isSharing());
		sink->setVideoFrame(portrait);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 2; }));
		QVERIFY(preview.isSharing());
		const auto resized = sent.last().at(3).toByteArray();
		auto decoder = VideoDecoder::create(640, 360);
		QVERIFY(decoder);
		const auto pixels = decoder->decode(std::span(reinterpret_cast< const std::uint8_t * >(resized.constData()),
													 static_cast< std::size_t >(resized.size())));
		QVERIFY(pixels);
		QVERIFY(pixels->at(180 * 640) < 32);
		QVERIFY(pixels->at(180 * 640 + 320) > 128);
		preview.setPanelSuspended(true);
		QVERIFY(preview.isSharing());
		preview.updateViewers(42, 0, false);
		QCOMPARE(transport.size(), 2);
		QVERIFY(!transport.last().at(1).toBool());
		preview.updateViewers(42, 1, true);
		QVERIFY(QTest::qWaitFor([&]() { return sent.size() == 3; }));
		preview.setPanelSuspended(false);
		auto *remote = preview.addRemoteVideo(QStringLiteral("Remote camera"));
		QVERIFY(!preview.endShare(42).isEmpty());
		QVERIFY(preview.endShare(42).isEmpty());
		QVERIFY(!preview.isSharing());
		QVERIFY(remote->isVisible());
		QVERIFY(!preview.findChild< VideoSurface * >()->videoSink()->videoFrame().isValid());
		QCOMPARE(stopped.size(), 0);
		QVERIFY(!share->isEnabled());
		preview.findChild< VideoSurface * >()->videoSink()->setVideoFrame(frame);
		share->setChecked(true);
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 3; }));
		preview.acknowledgeShare(requested.last().at(2).toUInt(), 43);
		preview.setDestination(10, QStringLiteral("Lobby"));
		QVERIFY(!preview.isSharing());
		QVERIFY(remote->isVisible());
		QCOMPARE(stopped.size(), 1);

	}

	void sharedSoundIsBoundedAndDecodable() {
		ScreenAudio::Frame frame;
		frame.fill(1200);
		ScreenAudio::Buffer buffer;
		for (int i = 0; i < 8; ++i)
			buffer.append(frame.data(), sizeof(frame));
		for (int i = 0; i < 3; ++i)
			QVERIFY(buffer.read(frame));
		QVERIFY(!buffer.read(frame));
		ScreenAudio::Encoder encoder;
		ScreenAudio::Decoder decoder;
		const auto packet = encoder.encode(frame);
		QVERIFY(!packet.isEmpty());
		QVERIFY(packet.size() <= VideoLimits::MaxScreenAudioBytes);
		QVERIFY(decoder.decode(packet, frame));
		QVERIFY(!decoder.decode({}, frame));
		QVERIFY(!decoder.decode(QByteArray(VideoLimits::MaxScreenAudioBytes + 1, 0), frame));
		QVERIFY(!VideoLimits::validScreenAudio(0, 2, false, 128));
		QVERIFY(!VideoLimits::validScreenAudio(0, 1, true, 128));
		QVERIFY(VideoLimits::validScreenAudio(0, 1, false, 128));
	}

	void sharedSoundDiscardsLateAndDuplicatePackets() {
		ScreenAudioQueue queue;
		using namespace std::chrono_literals;
		const auto now = VideoFrameAssembly::Clock::now();
		queue.push(2, "second", now);
		queue.push(1, "first", now);
		queue.push(1, "duplicate", now);
		QCOMPARE(queue.take(now), QByteArray("first"));
		QVERIFY(queue.take(now).isEmpty());
		QCOMPARE(queue.take(now + 20ms), QByteArray("second"));
		queue.push(1, "late", now);
		queue.push(3, "expired", now);
		QVERIFY(queue.take(now + 150ms).isEmpty());
		for (unsigned int i = 4; i <= 14; ++i)
			queue.push(i, QByteArray::number(i), now + 200ms);
		QCOMPARE(queue.take(now + 210ms), QByteArray("9"));
	}

	void captureVirtualDesktop() {
		// CI provides a dedicated, empty Xvfb display. Never capture a developer's
		// desktop during ordinary ctest runs.
		if (qEnvironmentVariable("MUMBLE_TEST_XVFB") != QLatin1String("1"))
			QSKIP("Requires an isolated Xvfb display");
		QCOMPARE(QGuiApplication::platformName(), QStringLiteral("xcb"));
		QWidget marker;
		marker.setStyleSheet(QStringLiteral("background-color: white"));
		marker.setGeometry(960, 480, 240, 160);
		marker.show();
		QVERIFY(QTest::qWaitForWindowExposed(&marker));

		VideoPreview preview;
		preview.setGeometry(30, 30, 400, 240);
		preview.setDestination(1, QStringLiteral("Virtual display"));
		preview.setSharingAvailable(true);
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		QSignalSpy sent(&preview, &VideoPreview::encodedFrame);
		QTimer::singleShot(0, &preview, []() {
			if (auto *picker = qobject_cast< QInputDialog * >(QApplication::activeModalWidget()))
				picker->accept();
		});
		preview.screenAction()->trigger();
		QVERIFY(QTest::qWaitFor([&]() { return requested.size() == 1; }, 10000));
		QCOMPARE(requested.first().at(1).toSize(), QSize(1280, 720));
		preview.acknowledgeShare(requested.first().at(2).toUInt(), 42);
		preview.updateViewers(42, 1, true);
		QVERIFY(QTest::qWaitFor([&]() { return !sent.isEmpty(); }));
		QVERIFY(sent.first().at(2).toBool());
		const auto payload = sent.first().at(3).toByteArray();
		auto decoder = VideoDecoder::create(1280, 720);
		QVERIFY(decoder);
		const auto pixels = decoder->decode(std::span(reinterpret_cast< const std::uint8_t * >(payload.constData()),
													 static_cast< std::size_t >(payload.size())));
		QVERIFY(pixels);
		// Sample the luma plane inside and outside the white marker.
		QVERIFY(pixels->at(560 * 1280 + 1080) > 200);
		QVERIFY(pixels->at(560 * 1280 + 860) < 60);
		preview.stopSharing();
		QVERIFY(!preview.isSharing());
		QVERIFY(!preview.findChild< QScreenCapture * >()->isActive());
	}

	void previewSinkFeedsEncoder() {
		if (!VideoEncoder::create(16, 16, 10, 1200000))
			QSKIP("FFmpeg does not include libvpx");
		VideoPreview preview;
		preview.show();
		auto *action = preview.findChild< QAction * >(QStringLiteral("testCodec"));
		QVERIFY(action->isCheckable());
		action->setChecked(true);
		QVideoFrame frame(QVideoFrameFormat(QSize(16, 16), QVideoFrameFormat::Format_BGRA8888));
		QVERIFY(frame.map(QVideoFrame::WriteOnly));
		std::fill_n(frame.bits(0), frame.mappedBytes(0), 128);
		frame.unmap();
		preview.findChild< VideoSurface * >()->videoSink()->setVideoFrame(frame);
		QVERIFY(QTest::qWaitFor([&]() { return action->toolTip().contains(QStringLiteral("Latest VP8 frame")); }));
	}

	void measureLocalVideoPipeline_data() {
		QTest::addColumn<int>("width");
		QTest::addColumn<int>("height");
		QTest::addColumn<int>("fps");
		QTest::addColumn<int>("bitrate");
		QTest::newRow("camera") << 640 << 360 << 15 << 300000;
		QTest::newRow("screen") << 1280 << 720 << VideoLimits::ScreenFps << VideoLimits::ScreenBitrate;
		QTest::newRow("tcp-screen") << 1280 << 720 << VideoLimits::TcpScreenFps << VideoLimits::TcpScreenBitrate;
	}

	void measureLocalVideoPipeline() {
		QFETCH(int, width);
		QFETCH(int, height);
		QFETCH(int, fps);
		QFETCH(int, bitrate);
		auto encoder = VideoEncoder::create(width, height, fps, bitrate);
		auto decoder = VideoDecoder::create(width, height);
		QVERIFY(encoder && decoder);
		VideoFrameAssembly assembly;
		VideoFrameQueue queue;
		std::vector< std::uint8_t > pixels(static_cast< std::size_t >(width * height * 3 / 2), 128);
		std::vector<double> times;
		for (int frame = 0; frame < 2 * fps; ++frame) {
			for (int y = 0; y < height; ++y)
				for (int x = 0; x < width; ++x)
					pixels[static_cast< std::size_t >(y * width + x)] = ((x + frame * 3) / 32 + y / 32) % 2 ? 50 : 210;
			const auto start = VideoFrameAssembly::Clock::now();
			const auto packet = encoder->encode(pixels, frame == fps);
			QVERIFY(packet);
			const QByteArray data(reinterpret_cast< const char * >(packet->bytes.data()),
								  static_cast< qsizetype >(packet->bytes.size()));
			const int count = static_cast< int >((data.size() + VideoLimits::FragmentBytes - 1) / VideoLimits::FragmentBytes);
			std::optional< QByteArray > complete;
			for (int index = count - 1; index >= 0; --index) {
				if (frame == 2 && index == 0)
					continue;
				complete = assembly.add(static_cast< std::uint64_t >(frame), index, count,
										data.mid(index * VideoLimits::FragmentBytes, VideoLimits::FragmentBytes));
			}
			if (frame == 2) {
				QVERIFY(!complete);
				continue;
			}
			QVERIFY(complete);
			queue.push(static_cast< std::uint64_t >(frame), packet->keyframe, std::move(*complete));
			auto ready = queue.take();
			if (frame > 2 && frame < fps) {
				QVERIFY(!ready);
				continue;
			}
			QVERIFY(ready);
			if (frame == fps) {
				QVERIFY(packet->keyframe);
				decoder->reset();
			}
			const auto decoded = decoder->decode(std::span(reinterpret_cast< const std::uint8_t * >(ready->data.constData()),
														 static_cast< std::size_t >(ready->data.size())));
			QVERIFY(decoded);
			times.push_back(std::chrono::duration<double, std::milli>(VideoFrameAssembly::Clock::now() - start).count());
		}
		std::sort(times.begin(), times.end());
		qInfo() << "Local VP8 processing p95 (ms)" << times.at((times.size() * 95 - 1) / 100);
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

	void requestsRecoveryImmediatelyAfterHealthyPlayback() {
		VideoRecovery recovery;
		const auto now = VideoRecovery::Clock::now();
		QVERIFY(!recovery.shouldRequest(true, now));
		QVERIFY(!recovery.shouldRequest(false, now));
		QVERIFY(recovery.shouldRequest(true, now));
		QVERIFY(!recovery.shouldRequest(true, now + std::chrono::milliseconds(999)));
		QVERIFY(recovery.shouldRequest(true, now + std::chrono::seconds(1)));
	}

	void recoveryBacksOffAndLimitsIntermittentLoss() {
		VideoRecovery recovery;
		const auto now = VideoRecovery::Clock::now();
		using namespace std::chrono_literals;
		QVERIFY(!recovery.shouldRequest(false, now));
		QVERIFY(recovery.shouldRequest(true, now));
		QVERIFY(!recovery.shouldRequest(false, now + 10ms));
		QVERIFY(!recovery.shouldRequest(true, now + 20ms));
		for (int attempt = 1; attempt <= 4; ++attempt)
			QVERIFY(recovery.shouldRequest(true, now + std::chrono::seconds(attempt)));
		QVERIFY(recovery.stalled());
		QVERIFY(!recovery.shouldRequest(true, now + 7s));
		QVERIFY(recovery.shouldRequest(true, now + 8s));
		QVERIFY(!recovery.shouldRequest(false, now + 9s));
		QVERIFY(!recovery.stalled());
	}

	void rejectsMislabelledRecoveryFrames() {
		VideoFrameQueue queue;
		queue.push(1, true, QByteArray::fromHex("010000"));
		QVERIFY(!queue.take()->validHeader(640, 360));
		queue.push(2, true, QByteArray::fromHex("0000009d012a80026801"));
		auto keyframe = queue.take();
		QVERIFY(keyframe->validHeader(640, 360));
		QVERIFY(!keyframe->validHeader(1280, 720));
	}

	void decodeFailureDropsDependentFramesButPreservesQueuedKeyframe() {
		VideoFrameQueue queue;
		queue.push(1, true, "key");
		QVERIFY(queue.take());
		queue.push(2, false, "delta");
		queue.discardDependentFrames();
		QVERIFY(queue.needsKeyframe());
		queue.push(3, false, "delta");
		QVERIFY(!queue.take());
		queue.push(4, true, "key");
		queue.push(5, false, "delta");
		queue.discardDependentFrames();
		QCOMPARE(queue.take()->number, 4u);
		QCOMPARE(queue.take()->number, 5u);
	}

	void preservesReferencesAndRecoversAfterOverflow() {
		VideoFrameQueue queue;
		queue.push(0, false, "delta");
		QVERIFY(!queue.take());
		queue.push(1, true, "key");
		queue.push(2, false, "delta");
		QCOMPARE(queue.take()->number, 1u);
		QCOMPARE(queue.take()->number, 2u);
		queue.push(4, false, "gap");
		QVERIFY(queue.needsKeyframe());
		queue.push(5, true, "key");
		for (unsigned int i = 6; i <= 9; ++i)
			queue.push(i, false, "delta");
		QVERIFY(queue.needsKeyframe());
		QVERIFY(!queue.take());
		queue.push(10, true, "recovered");
		QCOMPARE(queue.take()->data, QByteArray("recovered"));
	}

	void expiresLateFragmentsAndQueuedFrames() {
		VideoFrameAssembly assembly;
		const auto start = VideoFrameAssembly::Clock::now();
		const auto expired = start + VideoFrameAssembly::MaxAge;
		const QByteArray first(VideoFrameAssembly::FragmentBytes, 'a');
		QVERIFY(!assembly.add(1, 0, 2, first, start));
		QVERIFY(!assembly.expiredIncomplete(start));
		QVERIFY(assembly.expiredIncomplete(expired));
		QVERIFY(!assembly.add(1, 1, 2, "late", expired));
		QVERIFY(!assembly.add(1, 0, 2, first, expired));
		const auto fresh = assembly.add(2, 0, 1, "key", expired);
		QVERIFY(fresh);
		QVERIFY(!assembly.expiredIncomplete(expired));
		VideoFrameQueue queue;
		queue.push(2, true, *fresh, assembly.deadline());
		QVERIFY(!queue.take(expired + VideoFrameAssembly::MaxAge));
		QVERIFY(queue.needsKeyframe());
	}

	void rejectsInconsistentKeyframeFlags() {
		VideoFrameAssembly frame;
		const auto now = VideoFrameAssembly::Clock::now();
		const QByteArray first(VideoLimits::FragmentBytes, 'a');
		QVERIFY(!frame.add(1, 1, 2, "tail", now, false));
		QVERIFY(!frame.add(1, 0, 2, first, now, true));
		QVERIFY(!frame.add(1, 0, 2, first, now, false));
		QVERIFY(frame.add(2, 0, 1, "next", now, true));
	}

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

	void gridFocusShowsOnlySelectedFeed() {
		VideoPreview preview;
		preview.resize(720, 420);
		preview.showGridDemo();
		const auto tiles = preview.findChildren< QPushButton * >();
		QCOMPARE(tiles.size(), 6);
		auto *tile = tiles.first();
		const auto gridWidth = tile->width();
		for (auto *cell : tiles)
			QCOMPARE(cell->geometry(), cell->parentWidget()->rect());
		tile->click();
		QCoreApplication::processEvents();
		QVERIFY(tile->width() > gridWidth);
		for (auto *other : tiles)
			QCOMPARE(other->isVisible(), other == tile);
		QVERIFY(qAbs(9 * tile->width() - 21 * tile->height()) < 21);
		tile->click();
		QCoreApplication::processEvents();
		QCOMPARE(tile->width(), gridWidth);
		for (auto *other : tiles)
			QVERIFY(other->isVisible());
		auto *portrait = tiles.at(1);
		portrait->click();
		QCoreApplication::processEvents();
		QVERIFY(qAbs(16 * portrait->width() - 9 * portrait->height()) < 16);
		QVERIFY(!preview.findChild< QMediaCaptureSession * >()->camera());
	}

#ifdef USE_VIDEO_CODEC
	void cancelledScreenPickerDoesNotPublish() {
		if (QGuiApplication::platformName().startsWith("wayland"))
			QSKIP("Wayland uses a system picker");
		VideoPreview preview;
		preview.setSharingAvailable(true);
		QSignalSpy requested(&preview, &VideoPreview::publishRequested);
		bool cancelled = false;
		QTimer::singleShot(0, &preview, [&]() {
			auto *dialog = qobject_cast< QInputDialog * >(QApplication::activeModalWidget());
			if (dialog) {
				cancelled = true;
				dialog->reject();
			}
		});
		preview.screenAction()->trigger();
		QVERIFY(cancelled);
		QVERIFY(!preview.screenAction()->isChecked());
		QVERIFY(!preview.isSharing());
		QCOMPARE(requested.size(), 0);
	}

	void sharingIconsFollowTheme() {
		VideoPreview preview;
		QScopedValueRollback< QColor > restore(SkinColors::icon);
		for (const QColor &ink : { QColor(Qt::red), QColor(Qt::blue) }) {
			SkinColors::icon = ink;
			preview.refreshShareIcons();
			for (auto *action : { preview.cameraAction(), preview.screenAction() }) {
				const auto image = action->icon().pixmap(QSize(48, 48), 1.0).toImage();
				QCOMPARE(image.pixelColor(4, 20), ink);
			}
		}
	}

	void sharingControlsRemainAvailableWhileWatching() {
		VideoPreview preview;
		preview.resize(320, 240);
		preview.setSharingAvailable(true);
		preview.addRemoteVideo(QStringLiteral("Screen"));
		QCoreApplication::processEvents();
		for (auto *action : { preview.screenAction(), preview.cameraAction() }) {
			QVERIFY(action && !action->icon().isNull());
			QVERIFY(action->isVisible());
			QVERIFY(!action->isChecked());
		}
		QVERIFY(!preview.isSharing());
	}
#endif

	void channelChangeDetachesPendingCapture() {
		VideoPreview preview;
		preview.setDestination(1, QStringLiteral("Studio"));
		preview.show();
		auto *remote = preview.addRemoteVideo(QStringLiteral("Camera"));
		auto *session = preview.findChild< QMediaCaptureSession * >();
		session->setScreenCapture(preview.findChild< QScreenCapture * >());
		preview.setDestination(1, QStringLiteral("Renamed"));
		QVERIFY(session->screenCapture());
		preview.setDestination(2, QStringLiteral("Lobby"));
		QVERIFY(!session->screenCapture());
		QVERIFY(remote->isVisible());
	}

	void channelChangeInvalidatesOpenScreenPicker() {
		if (QGuiApplication::platformName().startsWith("wayland"))
			QSKIP("Wayland uses a system picker");
		VideoPreview preview;
		preview.setDestination(1, QStringLiteral("Studio"));
		preview.show();
		bool changed = false;
		QTimer::singleShot(0, &preview, [&]() {
			auto *dialog = qobject_cast< QInputDialog * >(QApplication::activeModalWidget());
			if (!dialog)
				return;
			preview.setDestination(2, QStringLiteral("Lobby"));
			changed = true;
			dialog->accept();
		});
		preview.setSharingAvailable(true);
		preview.previewScreen();
		QVERIFY(changed);
		QVERIFY(!preview.findChild< QMediaCaptureSession * >()->screenCapture());
	}

	void closingPreviewInvalidatesOpenScreenPicker() {
		VideoPreview preview;
		preview.show();
		bool dismissed = false;
		QTimer::singleShot(0, &preview, [&]() {
			auto *dialog = qobject_cast< QInputDialog * >(QApplication::activeModalWidget());
			if (!dialog)
				return;
			preview.stop();
			dismissed = true;
			dialog->accept();
		});
		preview.setSharingAvailable(true);
		preview.previewScreen();
		QVERIFY(dismissed);
		QVERIFY(preview.isHidden());
		QVERIFY(!preview.findChild< QMediaCaptureSession * >()->screenCapture());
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
		VideoSurface *video           = preview.findChild< VideoSurface * >();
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

	void restartingScreenCaptureIgnoresLatePortalSignals() {
		VideoPreview preview;
		auto *display = preview.findChild< QMediaCaptureSession * >();
		for (int i = 0; i < 3; ++i) {
			QPointer<QScreenCapture> previous = preview.findChild<QScreenCapture *>();
			QVERIFY(previous);
			display->setScreenCapture(previous);
			preview.stopSharing();
			QVERIFY(!display->screenCapture());
			auto captures = preview.findChildren<QScreenCapture *>();
			captures.removeAll(previous);
			QCOMPARE(captures.size(), 1);
			display->setScreenCapture(captures.first());
			QVERIFY(QMetaObject::invokeMethod(previous, "activeChanged", Qt::DirectConnection, Q_ARG(bool, false)));
			QCOMPARE(display->screenCapture(), captures.first());
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			QVERIFY(!previous);
		}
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
