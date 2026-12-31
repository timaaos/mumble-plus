// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "Settings.h"
#include <QVector>

struct LocalProfile {
	QString id, name, bio;
	QByteArray avatar;
	QByteArray banner;
	Settings::KeyPair certificate;
	bool original() const { return id.isEmpty(); }
};

// Changes are staged in a copy. Only publish a new selection after an atomic save.
struct LocalProfiles {
	QVector< LocalProfile > entries;
	int active      = 0;
	bool configured = false;
	bool valid      = true;
	const LocalProfile &current() const { return entries.at(active); }
	static LocalProfiles get();
	bool save() const;
	static QByteArray tokenKey(const QByteArray &digest);

private:
	static LocalProfiles load();
	static LocalProfiles &stored();
	QByteArray revision;
};
