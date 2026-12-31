// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QApplication>
#include <QPointer>
#include <QWidget>

namespace ThemePalette {
// Qt resolves palette(...) in widget-local sheets during stylesheet polish.
// The application palette is installed later, after Qt sets the theme's
// qproperties. Re-evaluate only the local sheets that depend on those roles.
inline void install(const QPalette &palette) {
	if (QApplication::palette() == palette)
		return;

	QApplication::setPalette(palette);
	QList< QPointer< QWidget > > targets;
	for (auto *widget : QApplication::allWidgets()) {
		if (widget->styleSheet().contains(QLatin1String("palette("), Qt::CaseInsensitive))
			targets.append(widget);
	}
	// Style change handlers can recreate child widgets.
	for (const auto &widget : targets) {
		if (widget)
			widget->setStyleSheet(widget->styleSheet());
	}
}
} // namespace ThemePalette
