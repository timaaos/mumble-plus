// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_TITLEBAR_H_
#define MUMBLE_MUMBLE_TITLEBAR_H_

#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenuBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWidget>

class TitleBar : public QWidget {
	Q_OBJECT
public:
	TitleBar(QMainWindow &window, QMenuBar &menu);
	void setCustomDecoration(bool enabled);
	void applyWindowFlags(Qt::WindowFlags flags);
	void refreshIcons();

	void setCompact(bool compact);

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

private:
	void toggleMaximized();
	void updateControls();
	Qt::Edges resizeEdges(const QPoint &position) const;
	QMainWindow &m_window;
	QMenuBar &m_menu;
	QWidget m_row;
	QLabel m_logo;
	QToolButton m_menuButton;
	QToolButton m_minimize;
	QToolButton m_maximize;
	QToolButton m_close;
	QHBoxLayout m_rowLayout;
	QVBoxLayout m_layout;
	bool m_custom = false;
};

#endif // MUMBLE_MUMBLE_TITLEBAR_H_
