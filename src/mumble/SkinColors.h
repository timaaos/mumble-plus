// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_SKINCOLORS_H_
#define MUMBLE_MUMBLE_SKINCOLORS_H_

#include <QColor>
#include <QIcon>
#include <QStringList>

namespace SkinColors {
inline QColor window;
inline QColor icon(0x44, 0xa3, 0xf2);
inline QColor idle(0x34, 0xa8, 0x53);
inline QColor speaking(0x44, 0xa3, 0xf2);
inline QColor whisper(0x9b, 0x59, 0xb6);
inline QColor shout(0xfb, 0xbc, 0x05);
inline QColor muted(0x7a, 0x7a, 0x7a);
inline QColor alert(0xea, 0x43, 0x35);
inline QColor foreground(Qt::white);

void configure(QStringList &paths, const QString &style);
QIcon serverBadge(const QString &title);
} // namespace SkinColors
#endif
