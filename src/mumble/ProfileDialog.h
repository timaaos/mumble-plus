// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QCoreApplication>
#include <QDate>
#include <QDialog>
#include <QIcon>

class QAction;
class QDialogButtonBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

class ProfileDialog : public QDialog {
	Q_DECLARE_TR_FUNCTIONS(ProfileDialog)
public:
	static constexpr int Deleted = QDialog::Accepted + 1;
	ProfileDialog(QWidget *parent, const QString &username, const QString &displayName, const QIcon &avatar,
				  bool connected, bool html, unsigned int limit, bool firstRun = false);
	void setBanner(const QByteArray &image);
	QByteArray banner;
	void setCertificateInfo(const QString &fingerprint, const QDate &expires);
	void setUsername(const QString &name);
	void setAvatar(const QIcon &avatar);
	void setImportMode(const QString &existingName, bool existing);
	void setDescription(const QString &text, bool formatted);
	QString username() const;
	QString comment() const;
	bool descriptionChanged() const;
	QPushButton *importBackup = nullptr;
	QAction *changeAvatar;
	QAction *pasteAvatar;
	QAction *removeAvatar;
	QPushButton *deleteProfile;
	QPushButton *exportProfile;
	int execPanel(QWidget *host);

	static QString hoverCard(const QIcon &avatar, const QString &name, const QString &description, const QString &status = {});

private:
	void validate();
	QLabel *m_picture;
	QPushButton *m_banner = nullptr;
	QLabel *m_hint;
	QLabel *m_count;
	QLineEdit *m_name;
	QPlainTextEdit *m_about;
	QDialogButtonBox *m_buttons;
	QString m_original;
	bool m_html;
	unsigned int m_limit;
};
