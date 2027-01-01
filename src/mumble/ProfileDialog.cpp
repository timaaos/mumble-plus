// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ProfileDialog.h"
#include "OutlineIcon.h"
#include "../ServerAvatar.h"
#include "Avatar.h"
#include <QApplication>
#include <QClipboard>
#include <QMimeData>
#include "EditorPanel.h"
#include "SkinColors.h"
#include <QFileDialog>
#include <QMenu>

#include <QPainter>
#include <QTimer>

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

namespace {
class AvatarEditButton final : public QPushButton {
public:
	using QPushButton::QPushButton;

protected:
	void paintEvent(QPaintEvent *event) override {
		if (underMouse() || hasFocus())
			QPushButton::paintEvent(event);
	}
};

class BannerButton final : public QPushButton {
public:
	using QPushButton::QPushButton;
	QPixmap picture;

protected:
	void paintEvent(QPaintEvent *event) override {
		QPushButton::paintEvent(event);
		if (picture.isNull())
			return;
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		QRect target(QPoint(), picture.size().scaled(size(), Qt::KeepAspectRatioByExpanding));
		target.moveCenter(rect().center());
		painter.drawPixmap(target, picture);
		if (underMouse())
			painter.fillRect(target, QColor(0, 0, 0, 40));
	}
};
} // namespace

ProfileDialog::ProfileDialog(QWidget *parent, const QString &username, const QString &displayName, const QIcon &avatar,
							 bool connected, bool html, unsigned int limit, bool firstRun)
	: QDialog(parent), m_html(html), m_limit(limit) {
	setWindowTitle(firstRun ? tr("Welcome to MumblePlus") : tr("Edit profile"));
	setMinimumWidth(360);
	auto *outer = new QVBoxLayout(this);
	outer->setContentsMargins(0,0,0,0);
	outer->setSpacing(0);
	auto *layout = new QVBoxLayout;
	outer->addLayout(layout);
	layout->setContentsMargins(20, 20, 20, 16);
	layout->setSpacing(8);
	if (firstRun) {
		auto *welcome = new QLabel(tr("Welcome to MumblePlus"), this);
		welcome->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: bold;"));
		layout->addWidget(welcome);
		auto *intro = new QLabel(tr("Choose a name other people will see on servers. You can change it later."), this);
		intro->setWordWrap(true);
		layout->addWidget(intro);
		layout->addSpacing(8);
	}
	if (!firstRun) {
		m_banner = new BannerButton(this);
		m_banner->setObjectName(QStringLiteral("banner"));
		m_banner->setAccessibleName(tr("Change banner"));
		m_banner->setToolTip(tr("Visible on compatible MumblePlus servers"));
		m_banner->setAutoDefault(false);
		m_banner->setCursor(Qt::PointingHandCursor);
		m_banner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		setBanner({});
		connect(m_banner, &QPushButton::clicked, this, [this] {
			const auto *mime = QApplication::clipboard()->mimeData();
			const bool canPaste = mime && mime->hasImage();
			if (!banner.isEmpty() || canPaste) {
				QMenu menu(this);
				auto *choose = menu.addAction(tr("Change banner"));
				auto *paste = menu.addAction(tr("Paste from clipboard"));
				paste->setVisible(canPaste);
				auto *reset = menu.addAction(tr("Remove banner"));
				reset->setVisible(!banner.isEmpty());
				auto *action = menu.exec(m_banner->mapToGlobal(m_banner->rect().bottomLeft()));
				if (action == paste) {
					const auto picture = Avatar::editBanner(this, QApplication::clipboard()->image());
					if (!picture.isEmpty())
						setBanner(picture);
					return;
				}
				if (action == reset)
					setBanner({});
				if (action != choose)
					return;
			}
			const auto path =
				QFileDialog::getOpenFileName(this, tr("Change banner"), {}, tr("Images (*.png *.jpg *.jpeg *.webp)"));
			if (!path.isEmpty()) {
				const auto data = Avatar::editBanner(this, path);
				if (!data.isEmpty())
					setBanner(data);
			}
		});
		outer->insertWidget(0,m_banner);
	}
	auto *header = new QHBoxLayout();
	header->setSpacing(16);
	m_picture = new QLabel(this);
	m_picture->setFixedSize(84, 84);
	setAvatar(avatar);
	header->addWidget(m_picture);
	m_picture->setAlignment(Qt::AlignCenter);
	QPainterPath rounded;
	rounded.addRoundedRect(QRectF(m_picture->rect()), 12, 12);
	m_picture->setMask(QRegion(rounded.toFillPolygon().toPolygon()));
	auto *identity = new QVBoxLayout();
	m_name         = new QLineEdit(username, this);
	m_name->setObjectName(QStringLiteral("profileName"));
	m_name->setAccessibleName(tr("Username"));
	m_name->setPlaceholderText(tr("Username"));
	m_name->setMinimumHeight(38);
	m_name->setMinimumWidth(0);
	m_name->setStyleSheet(QStringLiteral(
		"QLineEdit#profileName {font-size:22px;font-weight:bold;background:transparent;border:none;padding:3px 4px;}"
		"QLineEdit#profileName:hover, QLineEdit#profileName:focus {background:palette(base);border-radius:7px;}"));
	identity->setSpacing(4);
	identity->setAlignment(Qt::AlignVCenter);
	identity->addWidget(m_name);
	if (!firstRun) {
		auto *note = new QLabel(tr("Name changes apply on your next connection."), this);
		note->setWordWrap(true);
		note->setContentsMargins(6, 0, 0, 0);
		note->setVisible(false);
		connect(m_name, &QLineEdit::textChanged, note, [note, username](const QString &name) {
			note->setVisible(!username.isEmpty() && name.trimmed() != username);
		});
		identity->addWidget(note);
	}
	m_picture->setAccessibleName(displayName);
	pasteAvatar = new QAction(tr("Paste from clipboard"), this);
	changeAvatar = new QAction(tr("Change avatar"), this);
	removeAvatar = new QAction(tr("Remove avatar"), this);
	removeAvatar->setEnabled(false);
	changeAvatar->setEnabled(connected);
	if (connected) {
		auto *edit = new AvatarEditButton(m_picture);
		edit->setObjectName(QStringLiteral("editAvatar"));
		edit->setGeometry(m_picture->rect());
		edit->setAutoDefault(false);
		edit->setCursor(Qt::PointingHandCursor);
		edit->setAccessibleName(changeAvatar->text());
		edit->setToolTip(edit->accessibleName());
		edit->setStyleSheet(QStringLiteral(
			"QPushButton#editAvatar {background:transparent;border:none;padding:0;}"
			"QPushButton#editAvatar:hover, QPushButton#editAvatar:focus {background:rgba(0,0,0,110);}"));
		edit->setIcon(outlineIcon(OutlineIcons::pencil, Qt::white));
		edit->setIconSize(QSize(24, 24));
		connect(edit, &QPushButton::clicked, this, [this, edit] {
			const auto *mime = QApplication::clipboard()->mimeData();
			pasteAvatar->setVisible(mime && mime->hasImage());
			if (!removeAvatar->isEnabled() && !pasteAvatar->isVisible()) {
				changeAvatar->trigger();
				return;
			}
			QMenu menu(this);
			menu.addAction(changeAvatar);
			menu.addAction(pasteAvatar);
			if (removeAvatar->isEnabled())
				menu.addAction(removeAvatar);
			menu.exec(edit->mapToGlobal(edit->rect().bottomLeft()));
		});
	}
	header->addLayout(identity, 1);
	header->setContentsMargins(0, 0, 0, 10);
	layout->addLayout(header);
	auto label = [this](const QString &text, QWidget *field) {
		auto *caption = new QLabel(text, this);
		QFont bold    = caption->font();
		bold.setBold(true);
		caption->setFont(bold);
		caption->setBuddy(field);
		return caption;
	};
	m_about = new QPlainTextEdit(this);
	m_about->setMinimumHeight(66);
	m_about->setMaximumHeight(160);
	m_about->setTabChangesFocus(true);
	m_about->setAccessibleName(tr("About me"));
	m_about->setEnabled(false);
	m_about->setPlaceholderText(connected ? tr("Loading your description…") : tr("Connect to edit your profile."));
	auto *row = new QHBoxLayout();
	auto *aboutLabel = label(tr("About me"), m_about);
	row->addWidget(aboutLabel);
	row->addStretch();
	m_count = new QLabel(this);
	row->addWidget(m_count);
	layout->addLayout(row);
	layout->addWidget(m_about);
	m_hint = new QLabel(this);
	m_hint->setWordWrap(true);
	m_hint->setVisible(connected);
	layout->addWidget(m_hint);
	layout->addSpacing(8);
	m_buttons     = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
	deleteProfile = new QPushButton(tr("Delete…"), this);
	deleteProfile->setAutoDefault(false);
	deleteProfile->setFlat(true);
	deleteProfile->setStyleSheet(QStringLiteral("color: %1;").arg(SkinColors::alert.name()));
	deleteProfile->hide();
	exportProfile = new QPushButton(tr("Export profile…"), this);
	exportProfile->setAutoDefault(false);
	exportProfile->setFlat(true);
	exportProfile->setToolTip(tr("Export profile and certificate"));
	exportProfile->hide();
	layout->addWidget(exportProfile, 0, Qt::AlignLeading);
	auto *footer = new QHBoxLayout();
	footer->addWidget(deleteProfile);
	footer->addStretch();
	footer->addWidget(m_buttons);
	layout->addLayout(footer);
	connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	connect(m_name, &QLineEdit::textChanged, this, &ProfileDialog::validate);
	connect(m_about, &QPlainTextEdit::textChanged, this, &ProfileDialog::validate);
	validate();
	if (firstRun) {
		aboutLabel->hide();
		m_count->hide();
		m_about->hide();
		m_hint->hide();
		m_name->setFocus();
		m_name->setClearButtonEnabled(true);
		auto *submit = m_buttons->button(QDialogButtonBox::Save);
		submit->setText(tr("Create profile"));
		submit->setDefault(true);
		m_buttons->button(QDialogButtonBox::Cancel)->setText(tr("Quit"));
		importBackup = new QPushButton(tr("Import profile…"), this);
		importBackup->setAutoDefault(false);
		identity->addWidget(importBackup, 0, Qt::AlignLeading);
		resize(490, minimumSizeHint().height());
	} else {
		resize(490, 510);
	}
}

int ProfileDialog::execPanel(QWidget *host) {
	setObjectName(QStringLiteral("profileEditor"));
	m_about->setMaximumHeight(94);
	m_buttons->button(QDialogButtonBox::Save)->setObjectName(QStringLiteral("primarySave"));
	return EditorPanel::run(this, host, m_name, QStringLiteral("profileShade"));
}

void ProfileDialog::setBanner(const QByteArray &image) {
	banner = ServerAvatar::validProfileBanner(image) ? image : QByteArray();
	if (!m_banner)
		return;
	m_banner->setText(banner.isEmpty() ? tr("Add banner") : QString());
	static_cast< BannerButton * >(m_banner)->picture = QPixmap::fromImage(QImage::fromData(banner, "PNG"));
	m_banner->setFixedHeight(banner.isEmpty() ? 64 : 151);
	m_banner->update();
	m_banner->setStyleSheet(
		QStringLiteral("QPushButton#banner {border:0;border-radius:0; padding:0; background:palette(base);} "
					   "QPushButton#banner:hover {background:palette(button);}"));
}

void ProfileDialog::setCertificateInfo(const QString &fingerprint, const QDate &expires) {
	auto *box  = static_cast< QVBoxLayout * >(layout()->itemAt(layout()->count() - 1)->layout());
	auto *card = new QFrame(this);
	card->setObjectName(QStringLiteral("identityCard"));
	card->setStyleSheet(QStringLiteral("QFrame#identityCard { background:palette(base); border-radius:10px; }"));
	auto *fields = new QVBoxLayout(card);
	fields->setContentsMargins(12, 8, 12, 8);
	fields->setSpacing(4);
	auto *row = new QHBoxLayout;
	row->addWidget(new QLabel(tr("Certificate"), card));
	row->addStretch();
	row->addWidget(new QLabel(tr("Expires %1").arg(locale().toString(expires, QLocale::ShortFormat)), card));
	fields->addLayout(row);
	auto *copy = new QPushButton(card);
	copy->setObjectName(QStringLiteral("fingerprint"));
	copy->setAutoDefault(false);
	copy->setAccessibleName(tr("Copy fingerprint"));
	copy->setToolTip(tr("Copy fingerprint"));
	copy->setCursor(Qt::PointingHandCursor);
	copy->setStyleSheet(
		QStringLiteral("QPushButton#fingerprint {font-family:monospace;font-size:12px;text-align:left;padding:3px;}"));
	QString readable;
	for (int i = 0; i < fingerprint.size(); i += 4) {
		if (i)
			readable += i % 20 ? QLatin1Char(' ') : QLatin1Char('\n');
		readable += fingerprint.mid(i, 4);
	}
	copy->setText(readable);
	connect(copy, &QPushButton::clicked, this, [fingerprint, copy, readable] {
		QApplication::clipboard()->setText(fingerprint);
		copy->setText(tr("Copied"));
		QTimer::singleShot(1000, copy, [copy, readable] { copy->setText(readable); });
	});
	fields->addWidget(copy);
	box->insertWidget(box->count() - 1, card);
	box->removeWidget(exportProfile);
	row->addWidget(exportProfile);
	exportProfile->setText(QString());
	OutlineIcons::bind(exportProfile, "M12 3v12m-5-5 5 5 5-5M4 15v3a3 3 0 0 0 3 3h10a3 3 0 0 0 3-3v-3", 21,
					   QPalette::Highlight);
	exportProfile->setAccessibleName(tr("Export profile…"));
	exportProfile->setFixedSize(36, 36);
	exportProfile->setStyleSheet(QStringLiteral(
		"QPushButton {padding:0;border:none;border-radius:8px;} QPushButton:hover {background:palette(button);}"));
}

void ProfileDialog::setUsername(const QString &name) {
	m_name->setText(name);
	m_name->setFocus();
}

void ProfileDialog::setImportMode(const QString &existingName, bool existing) {
	m_buttons->button(QDialogButtonBox::Save)->setText(existing ? tr("Update profile") : tr("Import"));
	if (importBackup) {
		m_about->setVisible(!m_original.isEmpty());
		m_hint->show();
	}
	if (existing) {
		auto *notice = new QLabel(tr("This will update the existing profile for %1.").arg(existingName), this);
		notice->setTextFormat(Qt::PlainText);
		notice->setWordWrap(true);
		static_cast<QVBoxLayout *>(layout()->itemAt(layout()->count()-1)->layout())->insertWidget(0, notice);
	}
}

void ProfileDialog::setAvatar(const QIcon &avatar) {
	m_picture->setPixmap(avatar.pixmap(84, 84));
}

void ProfileDialog::setDescription(const QString &text, bool formatted) {
	m_about->setEnabled(true);
	m_about->setPlaceholderText(tr("Tell people a little about yourself…"));
	m_about->setPlainText(text);
	m_original = m_about->toPlainText();
	Q_UNUSED(formatted);
	m_hint->setText(tr("Servers you join can save your avatar and bio."));
	validate();
}

QString ProfileDialog::username() const {
	return m_name->text().trimmed();
}

QString ProfileDialog::comment() const {
	const QString text = m_about->toPlainText();
	return m_html ? text.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>")) : text;
}

bool ProfileDialog::descriptionChanged() const {
	return m_about->isEnabled() && m_about->toPlainText() != m_original;
}

void ProfileDialog::validate() {
	const auto length  = comment().size();
	const bool tooLong = descriptionChanged() && m_limit && length > m_limit;
	m_count->setText(m_limit && m_about->isEnabled() ? tr("%1 / %2").arg(length).arg(m_limit) : QString());
	m_count->setVisible(m_about->isEnabled() && m_limit && length > m_limit - m_limit / 5);
	m_count->setStyleSheet(tooLong ? QStringLiteral("color: %1").arg(SkinColors::alert.name()) : QString());
	m_buttons->button(QDialogButtonBox::Save)
		->setEnabled(!username().isEmpty() && username().compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) != 0
					 && !tooLong);
	if (exportProfile->property("hasCertificate").toBool())
		exportProfile->setEnabled(m_buttons->button(QDialogButtonBox::Save)->isEnabled());
}

QString ProfileDialog::hoverCard(const QIcon &avatar, const QString &name, const QString &description, const QString &status) {
	QBuffer png;
	png.open(QIODevice::WriteOnly);
	avatar.pixmap(96, 96).save(&png, "PNG");
	QString excerpt = description.simplified();
	if (excerpt.size() > 180) {
		excerpt.truncate(excerpt.at(179).isHighSurrogate() ? 179 : 180);
		excerpt.append(QChar(0x2026));
	}
	return QStringLiteral("<table cellspacing='6'><tr><td valign='top'><img width='64' height='64' "
						  "src='data:image/png;base64,%1'/></td><td width='230' valign='middle'>"
						  "<span style='font-size:16pt; font-weight:bold'>%2</span>%3</td></tr></table>")
		.arg(QString::fromLatin1(png.data().toBase64()), name.toHtmlEscaped(),
			 (status.isEmpty() ? QString() : QStringLiteral("<br/><b>") + status.toHtmlEscaped() + QStringLiteral("</b>"))
				 + (excerpt.isEmpty() ? QString() : QStringLiteral("<br/>") + excerpt.toHtmlEscaped()));
}
