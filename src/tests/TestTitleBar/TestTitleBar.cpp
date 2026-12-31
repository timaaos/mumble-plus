// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "CompactDivider.h"
#include "MenuMotion.h"
#include "SettingsChoice.h"
#include "SettingsSwitch.h"
#include "TitleBar.h"
#include "WidgetMotion.h"
#include <QScrollArea>
#include <QVBoxLayout>
#include <QWidgetAction>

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
	void menuScalesFromPointerCorner() {
		QWidget owner;
		MenuMotion::Installer installer(&owner);
		QMenu menu(&owner);
		menu.setStyleSheet(QStringLiteral("QMenu {background:#283044; padding:6px;} QMenu::item {padding:7px 24px;}"));
		menu.addAction(QStringLiteral("Copy message"));
		auto *volume = new QWidgetAction(&menu);
		volume->setDefaultWidget(new QSlider(Qt::Horizontal));
		menu.addAction(volume);
		menu.addAction(QStringLiteral("Reply"));
		menu.ensurePolished();
		if (!menu.style()->styleHint(QStyle::SH_Widget_Animate))
			QSKIP("Widget animations disabled");
		menu.popup(QPoint(40, 40));
		const auto pointer = menu.mapFromGlobal(QCursor::pos());
		const auto sample  = QPoint(pointer.x() > menu.width() / 2 ? menu.width() - 12 : 12,
                                   pointer.y() > menu.height() / 2 ? menu.height() - 12 : 12);
		const auto opposite = menu.rect().bottomRight() - sample;
		auto alpha          = [&](QPoint pos) {
            const auto image = menu.grab().toImage();
            return image.pixelColor(pos * image.devicePixelRatio()).alpha();
		};
		QVERIFY(alpha(sample) > 0);
		QCOMPARE(alpha(opposite), 0);
		QVERIFY(QTest::qWaitFor([&] { return alpha(opposite) == 255; }));
		QVERIFY(volume->defaultWidget()->isVisible());
		menu.hide();
	}

	void menuMotionPreservesKeyboardActivation() {
		QWidget owner;
		MenuMotion::Installer installer(&owner);
		QMenu menu(&owner);
		auto *action = menu.addAction(QStringLiteral("Open"));
		QSignalSpy activated(action, &QAction::triggered);
		menu.popup(QPoint(40, 40));
		QVERIFY(menu.property("menuMotion").toBool());
		QTest::keyClick(&menu, Qt::Key_Escape);
		QVERIFY(!menu.isVisible());
		QCOMPARE(activated.count(), 0);
		menu.popup(QPoint(40, 40));
		QVERIFY(menu.isVisible());
		menu.setActiveAction(action);
		QTest::keyClick(&menu, Qt::Key_Return);
		QCOMPARE(activated.count(), 1);
		QVERIFY(!menu.isVisible());
	}

	void languageSearchMapsToOriginalRow() {
		QWidget panel;
		panel.resize(390, 600);
		panel.show();
		QComboBox source;
		source.addItem(QStringLiteral("Default"));
		source.addItem(QStringLiteral("English"), QStringLiteral("en"));
		source.addItem(QStringLiteral("Deutsch"), QStringLiteral("de"));
		auto *picker =
			new SettingsChoice::Picker(&panel, &source, &panel, QStringLiteral("Language"), QStringLiteral("Search"));
		auto *query = picker->findChild< QLineEdit * >();
		auto *list  = picker->findChild< QListView * >();
		QVERIFY(query && list);
		query->setText(QStringLiteral("german"));
		QCOMPARE(list->model()->rowCount(), 1);
		QCOMPARE(source.currentIndex(), 0);
		QTest::keyClick(query, Qt::Key_Return);
		QCOMPARE(source.currentIndex(), 2);
	}

	void settingsPickerUsesDeviceModel() {
		QWidget panel;
		panel.resize(390, 600);
		QComboBox source;
		source.addItem(QStringLiteral("Default"), 1);
		source.addItem(QString(100, QLatin1Char('a')), 2);
		SettingsChoice::Row row(&panel, &source, QStringLiteral("Device"));
		row.setParent(&panel);
		panel.show();
		QSignalSpy changes(&source, &QComboBox::activated);
		row.click();
		QPointer< QListView > list = panel.findChild< QListView * >();
		QVERIFY(list);
		QCOMPARE(list->model(), source.model());
		QTest::keyClick(list, Qt::Key_Down);
		QTest::keyClick(list, Qt::Key_Escape);
		QVERIFY(QTest::qWaitFor([&] { return list.isNull(); }));
		QCOMPARE(source.currentData().toInt(), 1);
		row.click();
		list = panel.findChild< QListView * >();
		QVERIFY(list);
		QTest::keyClick(list, Qt::Key_Down);
		QTest::keyClick(list, Qt::Key_Return);
		QCOMPARE(source.currentData().toInt(), 2);
		QCOMPARE(changes.count(), 1);
		QCOMPARE(row.accessibleDescription(), source.currentText());
		source.setEnabled(false);
		QVERIFY(!row.isEnabled());
	}

	void settingsSwitchPreservesCheckboxInput() {
		QWidget host;
		SettingsSwitch toggle(&host);
		toggle.setObjectName(QStringLiteral("setting"));
		toggle.setText(QStringLiteral("A longer setting that wraps across several lines on narrow panels"));
		QVERIFY(toggle.heightForWidth(165) > toggle.heightForWidth(450));
		QCOMPARE(host.findChild< QCheckBox * >(QStringLiteral("setting")), static_cast< QCheckBox * >(&toggle));
		toggle.resize(300, toggle.heightForWidth(300));
		toggle.setChecked(true);
		host.show();
		QSignalSpy changes(&toggle, &QCheckBox::toggled);
		QTest::mouseClick(&toggle, Qt::LeftButton, Qt::NoModifier, QPoint(4, 16));
		QVERIFY(!toggle.isChecked());
		QTest::keyClick(&toggle, Qt::Key_Space);
		QVERIFY(toggle.isChecked());
		toggle.setDisabled(true);
		QTest::mouseClick(&toggle, Qt::LeftButton);
		QCOMPARE(changes.size(), 2);
	}

	void feedbackDoesNotInterceptClicks() {
		QWidget host;
		WidgetMotion::Buttons buttons(&host);
		QToolButton button(&host);
		button.resize(44, 44);
		host.show();
		QSignalSpy clicked(&button, &QAbstractButton::clicked);
		for (int i = 0; i < 3; ++i) {
			QTest::mousePress(&button, Qt::LeftButton);
			QCOMPARE(host.childAt(button.geometry().center()), &button);
			QTest::mouseRelease(&button, Qt::LeftButton);
			button.hide();
			button.show();
		}
		QCOMPARE(clicked.count(), 3);
		QCOMPARE(button.findChildren< QWidget * >(QString(), Qt::FindDirectChildrenOnly).size(), 1);
	}

	void interruptTabMotion() {
		QTabBar tabs;
		tabs.addTab(QStringLiteral("Chat"));
		tabs.addTab(QStringLiteral("Video"));
		tabs.resize(320, 40);
		WidgetMotion::TabIndicator indicator(&tabs);
		tabs.show();
		tabs.setCurrentIndex(1);
		tabs.setCurrentIndex(0);
		tabs.setCurrentIndex(1);
		QVERIFY(QTest::qWaitFor([&]() { return tabs.tabRect(1).contains(indicator.geometry()); }));
		tabs.setProperty("folded", true);
		QVERIFY(indicator.isHidden());
		tabs.setProperty("folded", false);
		tabs.resize(410, 40);
		QVERIFY(indicator.isVisible());
		QVERIFY(tabs.tabRect(1).contains(indicator.geometry()));
	}

	void wheelAccumulatesAndYieldsToManualScroll() {
		QScrollArea area;
		auto *body = new QWidget;
		body->resize(180, 2400);
		area.setWidget(body);
		area.resize(240, 320);
		WidgetMotion::WheelScroll scroll(&area);
		area.show();
		auto *bar = area.verticalScrollBar();
		bar->setSingleStep(10);
		const auto tick = [&](int delta) {
			QWheelEvent event(QPointF(20, 20), QPointF(20, 20), {}, QPoint(0, delta), Qt::NoButton, Qt::NoModifier,
							  Qt::NoScrollPhase, false);
			QApplication::sendEvent(area.viewport(), &event);
		};
		const int step = 10 * QApplication::wheelScrollLines();
		tick(-120);
		tick(-120);
		QVERIFY(QTest::qWaitFor([&]() { return bar->value() == step * 2; }));
		tick(120);
		QVERIFY(QTest::qWaitFor([&]() { return bar->value() == step; }));
		tick(-120);
		bar->setValue(420);
		QTest::qWait(200);
		QCOMPARE(bar->value(), 420);
	}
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
