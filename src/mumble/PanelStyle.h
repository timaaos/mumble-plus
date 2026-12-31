// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QString>

namespace PanelStyle {
inline QString scrollBars() {
	return QStringLiteral("QScrollBar { background: transparent; border: none; }"
						  "QScrollBar:vertical { width: 9px; margin: 6px 0; }"
						  "QScrollBar:horizontal { height: 12px; margin: 0 9px; }"
						  "QScrollBar::handle { border: none; border-radius: 3px; }"
						  "QScrollBar::handle:vertical { margin: 0 2px; min-height: 22px; }"
						  "QScrollBar::handle:horizontal { margin: 3px 0; min-width: 22px; }"
						  "QScrollBar::add-page, QScrollBar::sub-page, QScrollBar::add-line, QScrollBar::sub-line {"
						  "background: transparent; border: none; height: 0; width: 0; }");
}
inline QString contentTabs(bool folded) {
	const auto style = QStringLiteral(
		"QTabBar::tab, QTabBar::tab:top:selected { border:none; margin:0; padding:7px 12px; }"
		"QTabBar::tab:first { border-top-left-radius:12px; }"
		"QTabBar::tab:last { border-top-right-radius:12px; }"
		"QTabBar::tab:selected { background:palette(base); color:palette(text); }");
	return folded ? style + QStringLiteral("QTabBar::tab { background:palette(base); color:palette(text); }"
										  "QTabBar::tab:hover { background:palette(button); }")
				  : style + QStringLiteral("QTabBar::tab:!selected { background:palette(button); color:palette(button-text); }");
}

inline QString chat(bool composer, bool attached) {
	const auto corners = composer ? QStringLiteral("border-bottom-left-radius:10px; border-bottom-right-radius:10px;")
								  : attached ? QString() : QStringLiteral("border-top-left-radius:10px; border-top-right-radius:10px;");
	return QStringLiteral("QTextBrowser#qteLog, QTextEdit#qteChat { border:none; border-radius:0; margin:0; "
						  "padding:5px 7px; %1 }").arg(corners) + scrollBars();
}

inline QString tree() {
	return QStringLiteral("QTreeView { border: none; border-radius: 10px; outline: none; }"
						  "QTreeView::item, QTreeView::item:selected, QTreeView::item:hover,"
						  "QTreeView::item:selected:active, QTreeView::branch { border-color: transparent; }")
		   + scrollBars();
}
} // namespace PanelStyle
