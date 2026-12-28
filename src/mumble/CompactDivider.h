// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QDockWidget>
#include <QMainWindow>
#include <QMouseEvent>
#include <QTabBar>
#include <functional>
#include <utility>

// Cover the existing dock separator with a transparent drag target. The native
// separator stops at the chat editor's minimum height, before the tabs can fold.
class CompactDivider : public QWidget {
public:
	CompactDivider(QMainWindow &window, QDockWidget &dock, QTabBar &tabs, std::function< void() > updateLayout)
		: QWidget(&window), m_window(window), m_dock(dock), m_tabs(tabs), m_updateLayout(std::move(updateLayout)) {
		m_minimum = dock.minimumHeight();
		hide();
		setCursor(Qt::SplitVCursor);
		m_dock.installEventFilter(this);
		m_tabs.installEventFilter(this);
	}

	bool folded() const { return m_folded; }
	int paneHeight() const { return m_height > 0 ? m_height : m_window.height() / 2; }

	void applyHeight(bool compact, int minimumContentHeight = 110) {
		if (compact) {
			const int tabHeight = m_tabs.sizeHint().height();
			const int available = qMax(tabHeight, m_window.contentsRect().height() - 180);
			const int height    = folded() ? tabHeight : qMin(available, qMax(tabHeight + minimumContentHeight, paneHeight()));
			m_dock.setFixedHeight(height);
		} else {
			m_dock.setMaximumHeight(QWIDGETSIZE_MAX);
			m_dock.setMinimumHeight(m_minimum);
		}
	}

	void expand() {
		if (m_folded) {
			m_folded = false;
			m_updateLayout();
		}
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override {
		switch (event->type()) {
			case QEvent::Hide:
				m_dragging = false;
				hide();
				break;
			case QEvent::Move:
			case QEvent::Resize:
			case QEvent::Show:
				if (m_dock.isVisible() && m_tabs.isVisible()) {
					setGeometry(m_dock.x(), m_dock.y() - 6, m_dock.width(), 9);
					show();
					raise();
				}
				break;
			default:
				break;
		}
		return false;
	}

	void mousePressEvent(QMouseEvent *event) override {
		if (event->button() == Qt::LeftButton) {
			m_dragging = true;
			m_offset   = m_dock.y() - m_window.mapFromGlobal(event->globalPosition().toPoint()).y();
			event->accept();
		}
	}

	void mouseMoveEvent(QMouseEvent *event) override {
		if (m_dragging && event->buttons().testFlag(Qt::LeftButton)) {
			dragTo(event->globalPosition().toPoint());
		}
	}

	void mouseReleaseEvent(QMouseEvent *event) override {
		if (m_dragging && event->button() == Qt::LeftButton) {
			m_dragging = false;
			dragTo(event->globalPosition().toPoint());
		}
	}

private:
	void dragTo(const QPoint &global) {
		const int y         = m_window.mapFromGlobal(global).y() + m_offset;
		const int height    = m_window.contentsRect().bottom() - y + 1;
		const bool collapse = height <= m_tabs.sizeHint().height() + (m_folded ? 48 : 32);
		if (!collapse) {
			m_height = qMin(height, m_window.height());
		}
		m_folded = collapse;
		m_updateLayout();
	}

	QMainWindow &m_window;
	QDockWidget &m_dock;
	QTabBar &m_tabs;
	std::function< void() > m_updateLayout;
	int m_offset    = 0;
	int m_minimum   = 0;
	int m_height    = 0;
	bool m_folded   = false;
	bool m_dragging = false;
};
