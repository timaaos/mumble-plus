// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QString>

namespace PanelStyle {
inline QString scrollBars() {
	return QStringLiteral("QScrollBar { background: transparent; border: none; }"
						  "QScrollBar:vertical { width: 12px; margin: 9px 0; }"
						  "QScrollBar:horizontal { height: 12px; margin: 0 9px; }"
						  "QScrollBar::handle { border: none; border-radius: 3px; }"
						  "QScrollBar::handle:vertical { margin: 0 3px; min-height: 22px; }"
						  "QScrollBar::handle:horizontal { margin: 3px 0; min-width: 22px; }"
						  "QScrollBar::add-page, QScrollBar::sub-page, QScrollBar::add-line, QScrollBar::sub-line {"
						  "background: transparent; border: none; height: 0; width: 0; }");
}
inline QString tree() {
	return QStringLiteral("QTreeView { border: none; border-radius: 10px; outline: none; }"
						  "QTreeView::item, QTreeView::item:selected, QTreeView::item:hover,"
						  "QTreeView::item:selected:active, QTreeView::branch { border-color: transparent; }")
		   + scrollBars();
}
} // namespace PanelStyle
