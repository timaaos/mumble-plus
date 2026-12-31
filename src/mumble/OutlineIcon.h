// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once
#include <QIcon>
#include <QPainter>
#include <QSvgRenderer>

inline QIcon outlineIcon(const QByteArray &path, QColor color) {
	QSvgRenderer svg(
		QByteArray("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path fill='none' stroke='")
		+ color.name().toLatin1() + "' stroke-width='1.7' stroke-linecap='round' stroke-linejoin='round' d='" + path
		+ "'/></svg>");
	QPixmap image(48, 48);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	svg.render(&painter);
	return QIcon(image);
}
