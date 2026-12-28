// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "CompactDivider.h"
#include "TitleBar.h"
#include <QVBoxLayout>

#include <QCloseEvent>
#include <QPointer>
#include <QtTest>

class RejectCloseWindow : public QMainWindow {
protected:
	void closeEvent(QCloseEvent *event) override { event->ignore(); }
};

class TestTitleBar : public QObject {
	Q_OBJECT
private slots:
	void initTestCase() { QDir::setSearchPaths(QStringLiteral("skin"), { QStringLiteral(":/themes/Default") }); }
	void menuSurvivesReparentingAndNativeFallback() {
		QMainWindow window;
		QPointer< QMenuBar > menu(window.menuBar());
		QAction *action = menu->addAction(QStringLiteral("Test menu"));
		TitleBar title(window, *menu);
		title.setCustomDecoration(true);
		window.show();
		QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
		QVERIFY(menu);
		QVERIFY(menu->actions().contains(action));
		QCOMPARE(window.menuWidget(), &title);
		QVERIFY(window.contentsMargins().left() > 0);
		title.setCustomDecoration(false);
		QVERIFY(menu);
		QVERIFY(menu->actions().contains(action));
		QCOMPARE(window.contentsMargins(), QMargins());
	}

	void switchingMinimalViewPreservesVisibility() {
		QMainWindow window;
		QPointer< QMenuBar > menu(window.menuBar());
		TitleBar title(window, *menu);
		title.setCustomDecoration(true);
		title.applyWindowFlags(Qt::Window | Qt::FramelessWindowHint);
		QVERIFY(window.isHidden());
		window.show();
		for (int i = 0; i < 6; ++i) {
			const bool minimal = i % 2 == 0;
			title.setCustomDecoration(!minimal);
			title.applyWindowFlags(minimal ? Qt::WindowFlags(Qt::Window) : Qt::Window | Qt::FramelessWindowHint);
			menu->setVisible(!minimal);
			QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
			QCoreApplication::processEvents();
			QVERIFY(menu);
			QVERIFY(window.isVisible());
			QCOMPARE(menu->isVisible(), !minimal);
		}
		window.hide();
		title.applyWindowFlags(Qt::Window);
		QVERIFY(window.isHidden());
	}

	void compactNavigation() {
		QMainWindow window;
		auto *menu = window.menuBar();
		for (int i = 0; i < 9; ++i) {
			menu->addMenu(QStringLiteral("Long translated menu %1").arg(i));
		}
		TitleBar title(window, *menu);
		title.setCustomDecoration(true);
		title.setCompact(true);
		window.resize(330, 480);
		window.show();
		QCoreApplication::processEvents();
		QVERIFY(menu->isHidden());
		QVERIFY(window.width() <= 330);
		auto *close = title.findChild< QToolButton * >(QStringLiteral("WindowClose"));
		QVERIFY(close && close->isVisible());
		QVERIFY(close->mapTo(&window, close->rect().topRight()).x() < window.width());
		window.resize(menu->sizeHint().width() + 320, 480);
		title.setCompact(false);
		QVERIFY(menu->isVisible());
	}

	void dragCompactDivider() {
		QMainWindow window;
		window.resize(400, 720);
		window.setCentralWidget(new QWidget());
		auto *dock = new QDockWidget(&window);
		dock->setTitleBarWidget(new QWidget());
		dock->setMinimumHeight(121);
		auto *panel  = new QWidget(dock);
		auto *layout = new QVBoxLayout(panel);
		layout->setContentsMargins(0, 0, 0, 0);
		auto *tabs = new QTabBar(panel);
		tabs->addTab(QStringLiteral("Chat"));
		tabs->addTab(QStringLiteral("Video"));
		auto *body = new QWidget(panel);
		body->setMinimumHeight(110);
		layout->addWidget(tabs);
		layout->addWidget(body, 1);
		dock->setWidget(panel);
		window.addDockWidget(Qt::BottomDockWidgetArea, dock);
		CompactDivider divider(window, *dock, *tabs, [&]() {
			body->setVisible(!divider.folded());
			divider.applyHeight(true);
		});
		window.show();
		QVERIFY(QTest::qWaitFor([&]() { return divider.isVisible(); }));
		QTest::mousePress(&divider, Qt::LeftButton);
		QTest::mouseRelease(&divider, Qt::LeftButton, Qt::NoModifier, divider.mapFrom(&window, QPoint(200, 705)));
		QVERIFY(divider.folded());
		QVERIFY(QTest::qWaitFor([&]() { return dock->height() == tabs->sizeHint().height(); }));
		QVERIFY(tabs->isVisible());
		QVERIFY(!body->isVisible());
		QTest::mousePress(&divider, Qt::LeftButton);
		QTest::mouseRelease(&divider, Qt::LeftButton, Qt::NoModifier, divider.mapFrom(&window, QPoint(200, 380)));
		QVERIFY(!divider.folded());
		QVERIFY(QTest::qWaitFor([&]() { return dock->height() > 300; }));
		QVERIFY(body->isVisible());
		const int expanded = dock->height();
		tabs->setCurrentIndex(1);
		divider.applyHeight(true);
		QCOMPARE(dock->height(), expanded);
		divider.applyHeight(false);
		QCOMPARE(dock->minimumHeight(), 121);
		QCOMPARE(dock->maximumHeight(), QWIDGETSIZE_MAX);
		tabs->hide();
		QVERIFY(!divider.isVisible());
	}

	void windowControlsPreserveCloseHandling() {
		RejectCloseWindow window;
		TitleBar title(window, *window.menuBar());
		title.setCustomDecoration(true);
		window.setWindowTitle(QStringLiteral("<b>Server name</b>"));
		window.show();
		QLabel *label = title.findChild< QLabel * >();
		QCOMPARE(label->toolTip(), window.windowTitle().toHtmlEscaped());
		QToolButton *maximize = nullptr;
		QToolButton *close    = nullptr;
		for (QToolButton *button : title.findChildren< QToolButton * >()) {
			if (button->accessibleName() == QStringLiteral("Maximize window")) {
				maximize = button;
			} else if (button->accessibleName() == QStringLiteral("Close window")) {
				close = button;
			}
		}
		QVERIFY(maximize);
		QVERIFY(close);
		QVERIFY(!maximize->icon().isNull());
		QVERIFY(!close->icon().isNull());
		const QMargins frame = window.contentsMargins();
		QCOMPARE(frame, QMargins(5, 0, 5, 5));
		QTest::mouseClick(maximize, Qt::LeftButton);
		QVERIFY(QTest::qWaitFor([&]() { return window.isMaximized(); }));
		QCOMPARE(window.contentsMargins(), frame);
		QTest::mouseClick(maximize, Qt::LeftButton);
		QVERIFY(QTest::qWaitFor([&]() { return !window.isMaximized(); }));
		window.showFullScreen();
		QVERIFY(QTest::qWaitFor([&]() { return window.isFullScreen(); }));
		QCOMPARE(window.contentsMargins(), frame);
		window.showNormal();
		QVERIFY(QTest::qWaitFor([&]() { return !window.isFullScreen(); }));
		QCOMPARE(window.contentsMargins(), frame);
		QTest::mouseClick(close, Qt::LeftButton);
		QVERIFY(window.isVisible());
	}
};

QTEST_MAIN(TestTitleBar)
#include "TestTitleBar.moc"
