// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "SkinColors.h"
#include "ThemeGallery.h"
#include "ThemeInfo.h"
#include "ThemePalette.h"
#include <QPushButton>
#include <QScopeGuard>

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QLineEdit>
#include <QRegularExpression>
#include <QScrollBar>
#include <QSvgRenderer>
#include <QTreeWidget>
#include <QtTest>
#include <cmath>

static double contrast(QColor a, QColor b) {
	auto luminance = [](QColor color) {
		auto linear = [](double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
		return 0.05 + 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) + 0.0722 * linear(color.blueF());
	};
	const double ratio = luminance(a) / luminance(b);
	return qMax(ratio, 1.0 / ratio);
}

class TestBundledThemes : public QObject {
	Q_OBJECT
private slots:
	void locallyStyledControlsFollowPalette() {
		const auto original = qApp->palette();
		const auto restore = qScopeGuard([&] { ThemePalette::install(original); });
		QWidget sidebar;
		sidebar.setStyleSheet(QStringLiteral("background:palette(base);"));
		QPushButton add;
		add.setStyleSheet(QStringLiteral("background:palette(highlight);border:none;"));
		sidebar.show();
		add.show();
		for (const bool monokai : { false, true, false }) {
			QPalette palette = original;
			const QColor base(monokai ? 0x272822 : 0x1b1c2b);
			const QColor accent(monokai ? 0xf92672 : 0xc6a0f6);
			palette.setColor(QPalette::Base, base);
			palette.setColor(QPalette::Highlight, accent);
			ThemePalette::install(palette);
			QCOMPARE(sidebar.grab().toImage().pixelColor(5, 5), base);
			QCOMPARE(add.grab().toImage().pixelColor(5, 5), accent);
		}
	}

	void responsiveGallery() {
		ThemeGallery gallery;
		gallery.resize(460, gallery.height());
		for (int i = 0; i < 13; ++i) {
			gallery.addItem(QStringLiteral("Theme %1").arg(i));
		}
		gallery.show();
		QCoreApplication::processEvents();
		QVERIFY(gallery.isWrapping());
		QCOMPARE(gallery.horizontalScrollBar()->maximum(), 0);
		QVERIFY(gallery.verticalScrollBar()->maximum() > 0);
		gallery.setCurrentRow(12);
		gallery.scrollToItem(gallery.currentItem());
		QVERIFY(gallery.viewport()->rect().intersects(gallery.visualItemRect(gallery.currentItem())));
		const auto *selected = gallery.currentItem();
		QVERIFY(gallery.filter(QStringLiteral("  tHeMe 5 ")));
		QVERIFY(!gallery.item(5)->isHidden());
		QVERIFY(selected->isHidden());
		QVERIFY(!gallery.filter(QStringLiteral("missing")));
		QVERIFY(gallery.filter(QString()));
		QCOMPARE(gallery.currentItem(), selected);
		QVERIFY(!selected->isHidden());
		gallery.resize(280, gallery.height());
		QCoreApplication::processEvents();
		QCOMPARE(gallery.horizontalScrollBar()->maximum(), 0);
		QVERIFY(gallery.visualItemRect(gallery.item(1)).top() > gallery.visualItemRect(gallery.item(0)).top());
	}

	void packagedStyles_data() {
		QTest::addColumn< QString >("family");
		QTest::addColumn< QString >("style");
		for (const QString &name : { QStringLiteral("Latte"), QStringLiteral("Frappe"), QStringLiteral("Macchiato"),
									 QStringLiteral("Mocha") }) {
			QTest::newRow(qPrintable(name)) << QStringLiteral("Catppuccin") << name;
		}
		for (const QString &name : { QStringLiteral("Dracula"), QStringLiteral("Kanagawa"), QStringLiteral("Monokai"),
									 QStringLiteral("Nord"), QStringLiteral("One Dark"), QStringLiteral("Tokyo Night") }) {
			QTest::newRow(qPrintable(name)) << name << QStringLiteral("Dark");
		}
		for (const QString &name : { QStringLiteral("Ayu"), QStringLiteral("Everforest"), QStringLiteral("Gruvbox"),
									 QStringLiteral("Solarized") }) {
			QTest::newRow(qPrintable(name + QStringLiteral(" Dark"))) << name << QStringLiteral("Dark");
			QTest::newRow(qPrintable(name + QStringLiteral(" Light"))) << name << QStringLiteral("Light");
		}
		for (const QString &name : { QStringLiteral("Main"), QStringLiteral("Moon"), QStringLiteral("Dawn") }) {
			QTest::newRow(qPrintable(QStringLiteral("Rosé Pine ") + name)) << QStringLiteral("Rosé Pine") << name;
		}
		QTest::newRow("Classic Dark") << QStringLiteral("Mumble") << QStringLiteral("Dark");
		QTest::newRow("Classic Lite") << QStringLiteral("Mumble") << QStringLiteral("Lite");
	}

	void packagedStyles() {
		QFETCH(QString, family);
		QFETCH(QString, style);
		const ThemeMap themes = ThemeInfo::scanDirectory(QDir(QStringLiteral(":/themes")));
		QVERIFY(themes.contains(family));
		QVERIFY(themes[family].styles.contains(style));
		const ThemeInfo::StyleInfo info = themes[family].styles[style];
		QVERIFY(info.preview.exists());
		QSvgRenderer thumbnail(info.preview.filePath());
		QVERIFY(thumbnail.isValid());
		QVERIFY(info.getPlatformQss().filePath().startsWith(QStringLiteral(":/")));
		QFile stylesheet(info.getPlatformQss().filePath());
		QVERIFY(stylesheet.open(QIODevice::ReadOnly));
		const QString qss = QString::fromUtf8(stylesheet.readAll());
		QVERIFY(!qss.isEmpty());
		QVERIFY(!qss.contains(QLatin1Char('@')));
		if (family != QStringLiteral("Mumble")) {
			const bool light   = style == QStringLiteral("Latte") || style == QStringLiteral("Light")
							  || style == QStringLiteral("Dawn");
			const QString base = light ? QStringLiteral("Lite") : QStringLiteral("Dark");
			QFile reference(themes[QStringLiteral("Mumble")].styles[base].getPlatformQss().filePath());
			QVERIFY(reference.open(QIODevice::ReadOnly));
			const QRegularExpression color(QStringLiteral("#[a-fA-F0-9]{3,6}\\b"));
			QCOMPARE(QString(qss).replace(color, QString()),
					 QString::fromUtf8(reference.readAll()).replace(color, QString()));
		}
		QStringList paths{ info.getPlatformQss().path(), QStringLiteral(":/themes/Default") };
		SkinColors::configure(paths, style);
		static QString previousIcon;
		if (!previousIcon.isEmpty())
			QVERIFY(QFile::exists(previousIcon));
		previousIcon = paths.first() + QStringLiteral("/talking_on.svg");
		for (const auto &path : paths) {
			const auto candidate = path + QStringLiteral("/talking_on.svg");
			if (QFile::exists(candidate)) {
				previousIcon = candidate;
				break;
			}
		}
		QDir::setSearchPaths(QLatin1String("skin"), paths);
		const QImage logo = QIcon(QStringLiteral("skin:title-mark.svg")).pixmap(24, 24).toImage();
		QVERIFY(!logo.isNull());
		QCOMPARE(logo.pixelColor(12, 14).alpha(), 0);
		QCOMPARE(logo.pixelColor(4, 14), SkinColors::icon);
		QVERIFY(!QIcon(QStringLiteral("skin:config_basic.png")).pixmap(20, 20).isNull());
		if (family == QStringLiteral("Catppuccin") && style == QStringLiteral("Mocha")) {
			QCOMPARE(SkinColors::icon, QColor(QStringLiteral("#cba6f7")));
			QCOMPARE(SkinColors::speaking, QColor(QStringLiteral("#a6e3a1")));
			QFile svg(QStringLiteral("skin:actions/audio-input-microphone.svg"));
			QVERIFY(svg.open(QIODevice::ReadOnly));
			QVERIFY(svg.readAll().contains("#cba6f7"));
		}
		qApp->setStyleSheet(qss);
		QTreeWidget tree;
		QLineEdit input;
		tree.ensurePolished();
		input.ensurePolished();
		const QImage panel = tree.viewport()->grab().toImage();
		QVERIFY(!panel.isNull());
		const QColor base = panel.pixelColor(panel.rect().center());
		QVERIFY(contrast(SkinColors::window, base) >= 1.2);
		QVERIFY(contrast(SkinColors::idle, SkinColors::speaking) >= 3.0);
		QVERIFY(contrast(SkinColors::idle, SkinColors::foreground) >= 4.5);
		for (const auto &color : { SkinColors::speaking, SkinColors::alert, SkinColors::icon }) {
			QVERIFY(contrast(color, base) >= 3.0);
			QVERIFY(contrast(color, SkinColors::window) >= 3.0);
		}
		for (const auto *name : { "muted_self", "muted_server", "muted_local", "muted_suppressed", "muted_pushtomute",
								  "deafened_self", "deafened_server", "actions/audio-input-microphone-muted" }) {
			const QImage image = QIcon(QStringLiteral("skin:%1.svg").arg(QLatin1String(name))).pixmap(32, 32).toImage();
			bool found         = false;
			for (int y = 0; y < image.height(); ++y)
				for (int x = 0; x < image.width(); ++x)
					found |= image.pixelColor(x, y) == SkinColors::alert;
			QVERIFY2(found, name);
		}
		QVERIFY(!input.grab().isNull());
		qApp->setStyleSheet(QString());
	}
};

QTEST_MAIN(TestBundledThemes)
#include "TestBundledThemes.moc"
