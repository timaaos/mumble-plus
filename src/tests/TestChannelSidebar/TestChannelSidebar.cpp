// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "Avatar.h"
#include "ChannelSidebar.h"
#include "ChatImages.h"
#include "SkinColors.h"
#include <QScopedValueRollback>

#include "ProfileDialog.h"
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalSpy>
#include <QTreeWidget>
#include <QtTest>
#include <QTextDocument>
#include <memory>

class TestChannelSidebar : public QObject {
	Q_OBJECT
private slots:
	void imagePreview() {
		QTextDocument doc;
		const QString url = QStringLiteral("data:image/png;base64,fixture");
		QImage photo(1600, 900, QImage::Format_RGB32);
		photo.fill(Qt::red);
		doc.addResource(QTextDocument::ImageResource, QUrl(url), photo);
		QTextCursor cursor(&doc);
		cursor.insertImage(url);
		ChatImages::constrain(doc);
		const auto format = cursor.charFormat().toImageFormat();
		QCOMPARE(format.width(), 300.0);
		QVERIFY(format.height() <= 180);
		QCOMPARE(ChatImages::image(doc, format.name()).size(), photo.size());
		QVERIFY(ChatImages::image(doc, QStringLiteral("file:///test.png")).isNull());
	}

	void serverProfilePaintsContinuousBackground() {
		const QColor surface(42, 46, 52);
		QScopedValueRollback< QColor > reset(SkinColors::window, surface);
		QAction mute, deafen, settings;
		ChannelSidebar bar(nullptr, mute, deafen, settings, nullptr);
		bar.setStyleSheet(QStringLiteral("#ChannelSidebar { background-color: #121212; }"));
		bar.resize(320, bar.height());
		bar.show();
		QCoreApplication::processEvents();
		const auto image = bar.grab().toImage();
		for (int y : { ChannelSidebar::ProfileClearance - 1, ChannelSidebar::ProfileClearance + 2, bar.height() - 5 })
			QCOMPARE(image.pixelColor(QPoint(170, y) * image.devicePixelRatio()), surface);
	}

	void firstRunProfile() {
		ProfileDialog dialog(nullptr, {}, QStringLiteral("Your profile"), Avatar::displayIcon({}), true, false, 5000, true);
		dialog.setDescription({}, false);
		dialog.show();
		QCoreApplication::processEvents();
		auto *save = dialog.findChild< QDialogButtonBox * >()->button(QDialogButtonBox::Save);
		QVERIFY(dialog.importBackup && dialog.importBackup->isVisible());
		QVERIFY(!dialog.findChild< QPlainTextEdit * >()->isVisible());
		QVERIFY(!save->isEnabled());
		dialog.setUsername(QStringLiteral("SuperUser"));
		QVERIFY(!save->isEnabled());
		dialog.setUsername(QStringLiteral("  Fern  "));
		QVERIFY(save->isEnabled());
		QCOMPARE(dialog.username(), QStringLiteral("Fern"));
		QTest::keyClick(dialog.findChild< QLineEdit * >(), Qt::Key_Return);
		QCOMPARE(dialog.result(), static_cast< int >(QDialog::Accepted));
	}

	void profileCertificateDetails() {
		ProfileDialog dialog(nullptr, QStringLiteral("Fern"), QStringLiteral("Fern"), Avatar::displayIcon({}), true,
							 false, 5000);
		const QString digest(40, QLatin1Char('a'));
		dialog.setCertificateInfo(digest, QDate(2030, 1, 2));
		dialog.show();
		QCoreApplication::processEvents();
		auto *toggle = dialog.findChild< QToolButton * >();
		QVERIFY(toggle && !toggle->isChecked());
		toggle->click();
		QVERIFY(toggle->isChecked());
		for (auto *field : dialog.findChildren< QLineEdit * >()) {
			if (field->isReadOnly()) {
				QVERIFY(field->isVisible());
				QCOMPARE(field->text(), digest);
				toggle->click();
				QVERIFY(!field->isVisible());
				return;
			}
		}
		QFAIL("Missing certificate fingerprint");
	}

	void profileGeometryMatchesChannels() {
		QAction mute, deafen, settings;
		ChannelSidebar channels(new QTreeView(), mute, deafen, settings, nullptr);
		ChannelSidebar browser(nullptr, mute, deafen, settings, nullptr);
		for (auto *bar : { &channels, &browser }) {
			bar->resize(300, 480);
			bar->setUser(QStringLiteral("Tim"), QStringLiteral("Offline"));
			bar->show();
		}
		for (bool compact : { false, true, false }) {
			channels.setProfileAtTop(compact);
			browser.setProfileAtTop(compact);
			QCoreApplication::processEvents();
			QCOMPARE(channels.profileRect().size(), browser.profileRect().size());
			auto controls = [](ChannelSidebar &bar) {
				QList< QRect > result;
				for (auto *button : bar.findChildren< QToolButton * >())
					result << QRect(button->mapToGlobal(QPoint()) - bar.profileRect().topLeft(), button->size());
				return result;
			};
			QCOMPARE(controls(channels), controls(browser));
		}
	}

	void disconnectedProfileStrip() {
		QAction mute, deafen, settings;
		ChannelSidebar bar(nullptr, mute, deafen, settings, nullptr);
		bar.setUser(QStringLiteral("Tim"), {});
		bar.resize(320, bar.height());
		bar.show();
		auto *avatar = bar.findChild< QToolButton * >(QStringLiteral("ProfilePicture"));
		QVERIFY(avatar);
		QSignalSpy opens(&bar, &ChannelSidebar::editProfileRequested);
		for (bool compact : { false, true, false }) {
			bar.setProfileAtTop(compact);
			QCoreApplication::processEvents();
			const auto rect = bar.profileRect();
			const auto top  = avatar->mapToGlobal(QPoint(0, 0)).y();
			QCOMPARE(top, compact ? rect.center().y() - (avatar->height() - 1) / 2
								  : rect.top() - ChannelSidebar::AvatarOverhang);
			QVERIFY(bar.rect().contains(avatar->geometry()));
			QTest::mouseClick(avatar, Qt::LeftButton);
		}
		QCOMPARE(opens.size(), 3);
	}

	void narrowProfileImport() {
		ProfileDialog dialog(nullptr, QStringLiteral("Fern"), QStringLiteral("Fern"), Avatar::displayIcon({}), true,
							 false, 5000);
		dialog.setImportMode(QStringLiteral("northline"), true);
		dialog.setDescription(QStringLiteral("Weekend games"), false);
		dialog.removeAvatar->show();
		dialog.resize(360, 450);
		dialog.show();
		QCoreApplication::processEvents();
		for (auto *button : dialog.findChildren< QPushButton * >()) {
			if (!button->isVisible())
				continue;
			QVERIFY(button->width() >= button->fontMetrics().horizontalAdvance(button->text()));
			QVERIFY(dialog.rect().contains(QRect(button->mapTo(&dialog, QPoint()), button->size())));
		}
	}

	void localProfileName() {
		ProfileDialog dialog(nullptr, QStringLiteral("Tim"), QStringLiteral("Tim"), Avatar::displayIcon({}), true,
							 false, 5000);
		auto *field   = dialog.findChild< QLineEdit * >();
		auto *buttons = dialog.findChild< QDialogButtonBox * >();
		QVERIFY(field && buttons);
		field->setText(QStringLiteral("  SuPeRuSeR "));
		QVERIFY(!buttons->button(QDialogButtonBox::Save)->isEnabled());
		field->setText(QStringLiteral("Alex"));
		QVERIFY(buttons->button(QDialogButtonBox::Save)->isEnabled());
	}


	void selectionStaysInsideRoundedFrame() {
		QAction mute, deafen, settings;
		std::unique_ptr< ChannelSidebar > sidebar;
		QTreeWidget users;
		users.setHeaderHidden(true);
		users.setRootIsDecorated(false);
		users.setStyleSheet(QStringLiteral("QTreeWidget { border-radius: 10px; } "
										   "QTreeWidget::item:selected { background: #ff0000; }"));
		auto *root = new QTreeWidgetItem(&users, QStringList{ QStringLiteral("Root") });
		users.setCurrentItem(root);
		sidebar = std::make_unique< ChannelSidebar >(users, mute, deafen, settings);
		sidebar->setSidebarLayout(true, false);
		sidebar->show();
		for (const int width : { 320, 375 }) {
			sidebar->resize(width, 420);
			QCoreApplication::processEvents();
			const auto *viewport = users.viewport();
			const QImage image   = users.grab().toImage();
			auto pixel           = [&](int x) {
                const QPoint pos = viewport->mapTo(&users, QPoint(x, 0));
                return image.pixelColor(pos * image.devicePixelRatio());
			};
			QVERIFY(pixel(0) != QColor(Qt::red));
			QVERIFY(pixel(viewport->width() - 1) != QColor(Qt::red));
			QCOMPARE(pixel(viewport->width() / 2), QColor(Qt::red));
		}
		sidebar->setSidebarLayout(true, true);
		QVERIFY(users.viewport()->mask().isEmpty());
		sidebar->setSidebarLayout(true, false);
		QVERIFY(!users.viewport()->mask().isEmpty());
		sidebar->setSidebarLayout(false, false);
		QVERIFY(users.viewport()->mask().isEmpty());
	}

	void profileDescription() {
		ProfileDialog dialog(nullptr, QStringLiteral("Tim"), QStringLiteral("Tim"), Avatar::displayIcon({}), true, true,
							 16);
		auto *about   = dialog.findChild< QPlainTextEdit * >();
		auto *buttons = dialog.findChild< QDialogButtonBox * >();
		QVERIFY(about && buttons && !about->isEnabled());
		dialog.setDescription(QStringLiteral("Existing comment"), true);
		QVERIFY(!dialog.descriptionChanged());
		about->setPlainText(QStringLiteral("A & B\nC"));
		QVERIFY(dialog.descriptionChanged());
		QCOMPARE(dialog.comment(), QStringLiteral("A &amp; B<br/>C"));
		QVERIFY(buttons->button(QDialogButtonBox::Save)->isEnabled());
		about->setPlainText(QString(20, QLatin1Char('x')));
		QVERIFY(!buttons->button(QDialogButtonBox::Save)->isEnabled());
		about->clear();
		QVERIFY(dialog.descriptionChanged());
		QVERIFY(buttons->button(QDialogButtonBox::Save)->isEnabled());
		const auto card =
			ProfileDialog::hoverCard(Avatar::displayIcon({}), QStringLiteral("<i>"), QStringLiteral("<b>"));
		QVERIFY(card.contains(QStringLiteral("&lt;i&gt;")));
		QVERIFY(card.contains(QStringLiteral("&lt;b&gt;")));
		QVERIFY(card.contains(QStringLiteral("data:image/png;base64,")));
	}

	void liveStatusPreservesProfileExcerpt() {
		const QString status = QStringLiteral("Camera live · Screen sharing");
		const QString bio(180, QLatin1Char('x'));
		QTextDocument card;
		card.setHtml(ProfileDialog::hoverCard(Avatar::displayIcon({}), QStringLiteral("Alice"), bio, status));
		const auto text = card.toPlainText();
		QVERIFY(text.contains(QStringLiteral("Alice\n") + status + QLatin1Char('\n') + bio));
	}

	void squareFallbackAndActivityBorder() {
		const QColor blue(0x44, 0xa3, 0xf2);
		const auto idle = Avatar::displayIcon({}).pixmap(64, 64).toImage();
		QCOMPARE(idle.pixelColor(0, 0).alpha(), 0);
		QCOMPARE(idle.pixelColor(32, 1), QColor(0x34, 0xa8, 0x53));
		QCOMPARE(idle.pixelColor(32, 22), QColor(Qt::white));
		QCOMPARE(Avatar::displayIcon({}, blue).pixmap(64, 64).toImage().pixelColor(32, 1), blue);
		QPixmap image(64, 64);
		image.fill(Qt::red);
		const QIcon photo(image);
		QCOMPARE(Avatar::displayIcon(photo).pixmap(64, 64).toImage().pixelColor(0, 0).alpha(), 0);
		const auto active = Avatar::displayIcon(photo, blue).pixmap(64, 64).toImage();
		QCOMPARE(active.pixelColor(32, 1), blue);
		QCOMPARE(active.pixelColor(0, 0).alpha(), 0);
		QCOMPARE(active.pixelColor(32, 32), QColor(Qt::red));
	}

	void animatedDeltaAndDisposal() {
		// Red/red, red/blue, then red/transparent after clearing the previous canvas.
		const QByteArray source = QByteArray::fromHex("47494638396102000100810200ff00000000ff000000000000"
													  "21f904050a0002002c0000000002000100000202040a00"
													  "21f904090a0002002c0000000002000100000202440a00"
													  "21f904090a0001002c0000000002000100000202440a003b");
		QByteArray encoded      = Avatar::encode(source, QRect(1, 0, 1, 1), 2048);
		QVERIFY(!encoded.isEmpty());
		QVERIFY(Avatar::encode(source, QRect(1, 0, 1, 1), 128).isEmpty());
		QBuffer buffer(&encoded);
		QVERIFY(buffer.open(QIODevice::ReadOnly));
		QImageReader reader(&buffer, "gif");
		QCOMPARE(reader.imageCount(), 3);
		QCOMPARE(reader.read().pixelColor(128, 128), QColor(Qt::red));
		QCOMPARE(reader.read().pixelColor(128, 128), QColor(Qt::blue));
		QCOMPARE(reader.read().pixelColor(128, 128).alpha(), 0);
	}

	void animatedCropAndSpeech() {
		// A two-frame, single-pixel GIF with a red/blue global palette.
		const QByteArray source  = QByteArray::fromHex("47494638396101000100800000ff00000000ff"
														"21f904000a0000002c0000000001000100000202440100"
														"21f904000a0000002c00000000010001000002024c01003b");
		const QByteArray encoded = Avatar::encode(source, QRect(0, 0, 1, 1), Avatar::MaxBytes);
		QVERIFY(encoded.startsWith("GIF"));
		QBuffer input;
		input.setData(encoded);
		QVERIFY(input.open(QIODevice::ReadOnly));
		QImageReader animation(&input, "gif");
		QVERIFY(!animation.read().isNull());
		QCOMPARE(animation.nextImageDelay(), 100);
		Avatar player(encoded);
		auto sample = [&](bool speaking) { return player.frame(speaking).pixmap(32, 32).toImage().pixelColor(15, 15); };
		QCOMPARE(sample(false), QColor(Qt::red));
		QVERIFY(!player.isActive());
		QCOMPARE(sample(true), QColor(Qt::red));
		QVERIFY(player.isActive());
		QVERIFY(QTest::qWaitFor([&]() { return !player.isActive(); }));
		QCOMPARE(sample(true), QColor(Qt::blue));
		QVERIFY(QTest::qWaitFor([&]() { return !player.isActive(); }));
		QCOMPARE(sample(true), QColor(Qt::red));
		QVERIFY(QTest::qWaitFor([&]() { return !player.isActive(); }));
		QCOMPARE(sample(true), QColor(Qt::blue));
		QCOMPARE(sample(false), QColor(Qt::blue));
		QVERIFY(!player.isActive());
		QCOMPARE(sample(true), QColor(Qt::blue));
		QVERIFY(Avatar::encode(source, QRect(0, 0, 2, 2), Avatar::MaxBytes).isEmpty());
		QVERIFY(Avatar::encode("invalid", QRect(0, 0, 1, 1), Avatar::MaxBytes).isEmpty());
	}

	void controlsShareTheExistingActions() {
		QAction mute(QStringLiteral("Mute"));
		QAction deafen(QStringLiteral("Deafen"));
		QAction settings(QStringLiteral("Settings"));
		mute.setCheckable(true);
		deafen.setCheckable(true);
		std::unique_ptr< ChannelSidebar > sidebar;
		QTreeView users;
		sidebar = std::make_unique< ChannelSidebar >(users, mute, deafen, settings);
		sidebar->setSidebarLayout(true, false);
		sidebar->resize(320, 500);
		sidebar->show();
		auto *avatar = sidebar->findChild< QToolButton * >(QStringLiteral("ProfilePicture"));
		QVERIFY(avatar);
		QVERIFY(avatar->isEnabled());
		QImage picture(96, 32, QImage::Format_RGB32);
		picture.fill(Qt::red);
		QPainter painter(&picture);
		painter.fillRect(32, 0, 32, 32, Qt::blue);
		painter.end();
		QBuffer buffer;
		buffer.open(QIODevice::WriteOnly);
		QVERIFY(picture.save(&buffer, "PNG"));
		const QByteArray encoded = Avatar::encode(buffer.data(), QRect(32, 0, 32, 32), Avatar::MaxBytes);
		QCOMPARE(QImage::fromData(encoded).size(), QSize(256, 256));
		QVERIFY(Avatar::encode(buffer.data(), QRect(32, 0, 32, 32), 10).isEmpty());
		Avatar player(encoded);
		sidebar->setAvatar(Avatar::displayIcon(player.frame(false)));
		QCOMPARE(avatar->iconSize(), QSize(60, 60));
		sidebar->resize(260, 500);
		QCoreApplication::processEvents();
		QCOMPARE(sidebar->width(), 260);
		QVERIFY(avatar->width() >= avatar->iconSize().width());
		auto *panel  = sidebar->findChild< QWidget * >(QStringLiteral("UserPanel"));
		auto *status = sidebar->findChild< QLabel * >(QStringLiteral("UserPanelStatus"));
		QVERIFY(panel && status);
		QCOMPARE(panel->y() - avatar->y(), ChannelSidebar::AvatarOverhang);
		QVERIFY(panel->height() < avatar->height());
		sidebar->setProfileAtTop(true);
		QCoreApplication::processEvents();
		QCOMPARE(panel->y(), 0);
		QVERIFY(panel->geometry().contains(avatar->geometry()));
		QCOMPARE(panel->geometry().center().y(), avatar->geometry().center().y());
		QVERIFY(!avatar->geometry().intersects(users.geometry()));
		sidebar->setProfileAtTop(false);
		QCoreApplication::processEvents();
		QCOMPARE(panel->y() - avatar->y(), ChannelSidebar::AvatarOverhang);
		QVERIFY(status->x() > avatar->geometry().right());
		for (const auto *label : panel->findChildren< QLabel * >()) {
			if (label != status) {
				QCOMPARE(status->y() - label->geometry().bottom(), 2);
			}
		}
		sidebar->setSidebarLayout(true, true);
		QVERIFY(!avatar->isVisible());
		sidebar->setSidebarLayout(true, false);
		QVERIFY(avatar->isVisible());
		const QImage crop = avatar->icon().pixmap(avatar->iconSize()).toImage();
		QCOMPARE(crop.pixelColor(0, 0).alpha(), 0);
		QCOMPARE(crop.pixelColor(4, 4), QColor(Qt::blue));
		QCOMPARE(crop.pixelColor(55, 55), QColor(Qt::blue));
		QSignalSpy changed(sidebar.get(), &ChannelSidebar::editProfileRequested);
		avatar->click();
		QCOMPARE(changed.count(), 1);
		sidebar->setAvatar({});
		avatar->click();
		QCOMPARE(changed.count(), 2);
		for (auto *label : panel->findChildren< QLabel * >()) {
			if (label != status) {
				QTest::mouseClick(label, Qt::LeftButton);
			}
		}
		QCOMPARE(changed.count(), 3);
		QToolButton *muteButton = nullptr;
		for (QToolButton *button : sidebar->findChildren< QToolButton * >()) {
			if (button->defaultAction() == &mute) {
				muteButton = button;
			}
		}
		QVERIFY(muteButton);
		QSignalSpy triggered(&mute, &QAction::triggered);
		QTest::mouseClick(muteButton, Qt::LeftButton);
		QCOMPARE(triggered.count(), 1);
		QVERIFY(mute.isChecked());
		mute.trigger();
		QVERIFY(!muteButton->isChecked());
		sidebar->setUser(QStringLiteral("<b>username</b>"), QStringLiteral("Root"));
		for (QLabel *label : sidebar->findChildren< QLabel * >()) {
			QCOMPARE(label->textFormat(), Qt::PlainText);
		}
	}
};

QTEST_MAIN(TestChannelSidebar)
#include "TestChannelSidebar.moc"
