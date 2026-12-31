// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "LocalProfiles.h"
#include "../ServerAvatar.h"
#include "Avatar.h"
#include "Cert.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QMutex>
#include <QSaveFile>
#include <QSet>
#include <QUuid>
#include "Global.h"

namespace {
QMutex profileMutex;
QString path() {
	return Global::get().s.profileStorePath();
}
QByteArray fingerprint(const QByteArray &bytes) {
	return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
} // namespace

LocalProfiles &LocalProfiles::stored() {
	static LocalProfiles state = load();
	return state;
}

LocalProfiles LocalProfiles::get() {
	QMutexLocker lock(&profileMutex);
	auto result = stored();
	for (auto &entry : result.entries) {
		if (entry.original()) {
			entry.certificate = Global::get().s.kpCertificate;
			if (!result.configured) {
				entry.name = Global::get().s.qsUsername;
				if (entry.name.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0)
					entry.name.clear();
			}
		}
	}
	return result;
}

LocalProfiles LocalProfiles::load() {
	LocalProfiles result;
	result.entries.append(LocalProfile{});
	QFile file(path());
	if (!file.exists())
		return result;
	result.valid = false;
	if (!file.open(QIODevice::ReadOnly))
		return result;
	const auto bytes = file.readAll();
	const auto root  = QJsonDocument::fromJson(bytes).object();
	const auto array = root.value("profiles").toArray();
	const int index  = root.value("active").toInt(-1);
	if (index < 0 || index >= array.size() || root.value("version").toInt() != 1)
		return result;
	QSet< QString > ids;
	QVector< LocalProfile > entries;
	for (const auto &value : array) {
		const auto item = value.toObject();
		LocalProfile p;
		p.id     = item.value("id").toString();
		p.name   = item.value("name").toString();
		p.banner = QByteArray::fromBase64(item.value("banner").toString().toLatin1());
		if (!ServerAvatar::validProfileBanner(p.banner))
			p.banner.clear();
		p.bio    = item.value("bio").toString();
		p.avatar = QByteArray::fromBase64(item.value("avatar").toString().toLatin1());
		if (!item.value("id").isString() || ids.contains(p.id) || p.name.trimmed().isEmpty()
			|| p.avatar.size() > Avatar::MaxBytes
			|| p.name.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0)
			return result;
		ids.insert(p.id);
		if (!p.original()) {
			p.certificate =
				CertWizard::importCert(QByteArray::fromBase64(item.value("certificate").toString().toLatin1()));
			if (QUuid(p.id).isNull() || !CertWizard::validateCert(p.certificate))
				return result;
		}
		entries.append(p);
	}
	result.entries    = entries;
	result.active     = index;
	result.revision   = fingerprint(bytes);
	result.configured = result.valid = true;
	return result;
}

bool LocalProfiles::save() const {
	QMutexLocker lock(&profileMutex);
	if (!valid || active < 0 || active >= entries.size())
		return false;
	if (!QFileInfo(path()).absoluteDir().mkpath(QStringLiteral(".")))
		return false;
	QLockFile writer(path() + QStringLiteral(".lock"));
	if (!writer.tryLock())
		return false;
	QFile old(path());
	if (old.exists() ? (!old.open(QIODevice::ReadOnly) || fingerprint(old.readAll()) != revision) : !revision.isEmpty())
		return false;
	old.close();
	QJsonArray array;
	for (const auto &p : entries) {
		if (p.name.trimmed().isEmpty() || p.name.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0)
			return false;
		QJsonObject item{
			{ "banner", QString::fromLatin1(p.banner.toBase64()) },
			{ "id", p.id }, { "name", p.name }, { "bio", p.bio }, { "avatar", QString::fromLatin1(p.avatar.toBase64()) }
		};
		if (!p.original()) {
			if (!CertWizard::validateCert(p.certificate))
				return false;
			const auto data = CertWizard::exportCert(p.certificate);
			if (data.isEmpty())
				return false;
			item.insert("certificate", QString::fromLatin1(data.toBase64()));
		}
		array.append(item);
	}
	const auto bytes = QJsonDocument(QJsonObject{ { "version", 1 }, { "active", active }, { "profiles", array } })
						   .toJson(QJsonDocument::Compact);
	QSaveFile file(path());
	if (!file.open(QIODevice::WriteOnly) || !file.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner)
		|| file.write(bytes) != bytes.size() || !file.commit())
		return false;
	auto &state      = stored();
	state            = *this;
	state.configured = true;
	state.revision   = fingerprint(bytes);
	return true;
}

QByteArray LocalProfiles::tokenKey(const QByteArray &digest) {
	const auto profile = get().current();
	return profile.original() ? digest : profile.id.toLatin1() + ':' + digest;
}
