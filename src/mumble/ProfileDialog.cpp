// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ProfileDialog.h"
#include "SkinColors.h"

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

ProfileDialog::ProfileDialog(QWidget *parent, const QString &username, const QString &displayName, const QIcon &avatar,
							 bool connected, bool html, unsigned int limit, bool firstRun)
	: QDialog(parent), m_html(html), m_limit(limit) {
	setWindowTitle(firstRun ? tr("Welcome to MumblePlus") : tr("Edit profile"));
	setMinimumWidth(360);
	auto *layout = new QVBoxLayout(this);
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
	auto *header = new QHBoxLayout();
	header->setSpacing(16);
	m_picture = new QLabel(this);
	m_picture->setFixedSize(84, 84);
	setAvatar(avatar);
	header->addWidget(m_picture);
	auto *identity = new QVBoxLayout();
	auto *title    = new QLabel(this);
	title->setTextFormat(Qt::PlainText);
	title->setText(displayName);
	title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	title->setStyleSheet(QStringLiteral("font-size: 22px; font-weight: bold;"));
	identity->addWidget(title);
	changeAvatar = new QPushButton(firstRun ? tr("Choose avatar…") : tr("Change…"), this);
	changeAvatar->setAccessibleName(tr("Change avatar"));
	changeAvatar->setToolTip(tr("Change avatar"));
	changeAvatar->setAutoDefault(false);
	changeAvatar->setEnabled(connected);
	auto *pictureActions = new QHBoxLayout();
	removeAvatar         = new QPushButton(tr("Clear"), this);
	removeAvatar->setAutoDefault(false);
	removeAvatar->hide();
	pictureActions->addWidget(changeAvatar);
	pictureActions->addWidget(removeAvatar);
	pictureActions->addStretch();
	identity->addLayout(pictureActions);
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
	m_name = new QLineEdit(username, this);
	m_name->setMinimumHeight(34);
	auto refreshTitle = [title, displayName](const QString &name) {
		const auto text = name.trimmed().isEmpty() ? displayName : name;
		title->setText(title->fontMetrics().elidedText(text, Qt::ElideRight, qMax(160, title->width())));
		title->setToolTip(text.toHtmlEscaped());
	};
	connect(m_name, &QLineEdit::textChanged, title, refreshTitle);
	refreshTitle(username);
	layout->addWidget(label(tr("Username"), m_name));
	layout->addWidget(m_name);
	auto *note = new QLabel(tr("Name changes apply on your next connection."), this);
	note->setWordWrap(true);
	layout->addWidget(note);
	note->setVisible(!firstRun);
	layout->addSpacing(8);
	m_about = new QPlainTextEdit(this);
	m_about->setMinimumHeight(66);
	m_about->setMaximumHeight(160);
	m_about->setTabChangesFocus(true);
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

void ProfileDialog::setCertificateInfo(const QString &fingerprint, const QDate &expires) {
	auto *box = static_cast< QVBoxLayout * >(layout());
	auto *toggle = new QToolButton(this);
	toggle->setText(tr("Certificate"));
	toggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	toggle->setArrowType(Qt::RightArrow);
	toggle->setAutoRaise(true);
	toggle->setCheckable(true);
	auto *details = new QWidget(this);
	auto *fields = new QVBoxLayout(details);
	fields->setContentsMargins(0, 0, 0, 0);
	fields->addWidget(new QLabel(tr("Mumble fingerprint (SHA-1)"), details));
	auto *value = new QLineEdit(fingerprint, details);
	value->setReadOnly(true);
	value->setAccessibleName(tr("Mumble fingerprint (SHA-1)"));
	value->setCursorPosition(0);
	fields->addWidget(value);
	auto *actions = new QHBoxLayout();
	actions->addWidget(new QLabel(tr("Expires %1").arg(locale().toString(expires, QLocale::ShortFormat)), details));
	actions->addStretch();
	auto *copy = new QPushButton(tr("Copy fingerprint"), details);
	copy->setAutoDefault(false);
	actions->addWidget(copy);
	fields->addLayout(actions);
	connect(copy, &QPushButton::clicked, this, [fingerprint, copy]() {
		QApplication::clipboard()->setText(fingerprint);
		copy->setText(tr("Copied"));
	});
	details->hide();
	connect(toggle, &QToolButton::toggled, details, [toggle, details](bool expanded) {
		toggle->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow);
		details->setVisible(expanded);
	});
	box->insertWidget(box->count() - 1, toggle, 0, Qt::AlignLeading);
	box->insertWidget(box->count() - 1, details);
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
		changeAvatar->setText(tr("Change…"));
	}
	if (existing) {
		auto *notice = new QLabel(tr("This will update the existing profile for %1.").arg(existingName), this);
		notice->setTextFormat(Qt::PlainText);
		notice->setWordWrap(true);
		static_cast< QVBoxLayout * >(layout())->insertWidget(0, notice);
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
	m_count->setStyleSheet(tooLong ? QStringLiteral("color: %1").arg(SkinColors::alert.name()) : QString());
	m_buttons->button(QDialogButtonBox::Save)
		->setEnabled(!username().isEmpty() && username().compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) != 0
					 && !tooLong);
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
