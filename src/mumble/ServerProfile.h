// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "Avatar.h"
#include "Database.h"
#include "ServerAvatar.h"

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>

// Presentation data from a previous login, never a source of connection settings.
struct ServerProfile {
	QIcon avatar;
	QString description;

	static QByteArray key(const QString &host, unsigned short port) {
		const QByteArray address = host.toCaseFolded().toUtf8() + ':' + QByteArray::number(port);
		return QByteArray("server-profile:") + QCryptographicHash::hash(address, QCryptographicHash::Sha256);
	}

	static void save(Database &db, const QByteArray &id, const QByteArray &png, const QString &text) {
		QJsonObject record;
		if (!png.isEmpty()) {
			record.insert(QStringLiteral("avatar"), QString::fromLatin1(png.toBase64()));
		}
		if (!text.isEmpty()) {
			record.insert(QStringLiteral("description"), text.left(4096));
		}
		// Replace a previously advertised profile even if the server removed both fields.
		if (!record.isEmpty() || !db.blob(id).isEmpty()) {
			db.setBlob(id, QJsonDocument(record).toJson(QJsonDocument::Compact));
		}
	}

	static ServerProfile load(Database &db, const QByteArray &id) {
		const auto record = QJsonDocument::fromJson(db.blob(id)).object();
		ServerProfile profile;
		profile.description = record.value(QStringLiteral("description")).toString().left(4096);
		const auto png = QByteArray::fromBase64(record.value(QStringLiteral("avatar")).toString().toLatin1());
		if (ServerAvatar::hasValidHeader(png)) {
			const auto image = QImage::fromData(png, "PNG");
			if (image.size() == QSize(256, 256)) {
				profile.avatar = Avatar::displayIcon(QIcon(QPixmap::fromImage(image)));
			}
		}
		return profile;
	}
};
