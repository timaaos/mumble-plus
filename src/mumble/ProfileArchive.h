// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "LocalProfiles.h"

namespace ProfileArchive {
constexpr int MaxBytes = 2 * 1024 * 1024;
enum class Result { Profile, Certificate, Locked, Invalid };

QByteArray encode(const LocalProfile &profile, const QString &password);
Result decode(const QByteArray &bytes, const QString &password, LocalProfile &profile);
} // namespace ProfileArchive
