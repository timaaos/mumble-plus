// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "TitleBar.h"

#include <QApplication>
#include <QEvent>
#include <QFile>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QWindow>

namespace {
enum class Control { Minimize, Maximize, Restore, Close };

QIcon controlIcon(Control control, const QColor &color) {
	QIcon icon;
	for (int scale : { 1, 2, 3 }) {
		QPixmap pixmap(16 * scale, 16 * scale);
		pixmap.fill(Qt::transparent);
		pixmap.setDevicePixelRatio(scale);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(QPen(color, 1.25, Qt::SolidLine, Qt::FlatCap));
		switch (control) {
			case Control::Minimize:
				painter.drawLine(QPointF(2, 11.5), QPointF(14, 11.5));
				break;
			case Control::Maximize:
				painter.drawRect(QRectF(2.5, 2.5, 11, 11));
				break;
			case Control::Restore:
				painter.drawPolyline(
					QPolygonF{ { 5.5, 5.5 }, { 5.5, 2.5 }, { 13.5, 2.5 }, { 13.5, 10.5 }, { 10.5, 10.5 } });
				painter.drawRect(QRectF(2.5, 5.5, 8, 8));
				break;
			case Control::Close:
				painter.drawLine(QPointF(2.5, 2.5), QPointF(13.5, 13.5));
				painter.drawLine(QPointF(2.5, 13.5), QPointF(13.5, 2.5));
				break;
		}
		painter.end();
		icon.addPixmap(pixmap);
	}
	return icon;
}
} // namespace

TitleBar::TitleBar(QMainWindow &window, QMenuBar &menu)
	: QWidget(&window), m_window(window), m_menu(menu), m_row(this), m_logo(&m_row), m_menuButton(&m_row),
	  m_minimize(&m_row), m_maximize(&m_row), m_close(&m_row), m_rowLayout(&m_row), m_layout(this) {
	setObjectName(QLatin1String("ThemedTitleBar"));
	refreshIcons();
	m_logo.setFixedWidth(32);
	m_logo.setAccessibleName(QGuiApplication::applicationDisplayName());
	m_rowLayout.setContentsMargins(8, 0, 0, 0);
	m_rowLayout.setSpacing(0);
	m_rowLayout.addWidget(&m_logo);
	m_menuButton.setText(tr("Menu"));
	m_menuButton.setAutoRaise(true);
	m_menuButton.setPopupMode(QToolButton::InstantPopup);
	auto *popup = new QMenu(&m_menuButton);
	connect(popup, &QMenu::aboutToShow, this, [this, popup]() {
		popup->clear();
		popup->addActions(m_menu.actions());
	});
	m_menuButton.setMenu(popup);
	m_menuButton.hide();
	m_rowLayout.addWidget(&m_menuButton);
	m_rowLayout.addStretch(0);
	m_rowLayout.addSpacing(32);
	m_rowLayout.addWidget(&m_minimize);
	m_rowLayout.addWidget(&m_maximize);
	m_rowLayout.addWidget(&m_close);
	for (QToolButton *button : { &m_minimize, &m_maximize, &m_close }) {
		button->setFixedSize(42, 36);
		button->setAutoRaise(true);
	}
	m_close.setObjectName(QLatin1String("WindowClose"));
	m_minimize.setAccessibleName(tr("Minimize window"));
	m_close.setAccessibleName(tr("Close window"));
	m_minimize.setToolTip(tr("Minimize"));
	m_close.setToolTip(tr("Close"));
	m_layout.setContentsMargins(0, 0, 0, 0);
	m_layout.setSpacing(0);
	m_layout.addWidget(&m_row);
	m_layout.addWidget(&menu);
	window.setMenuWidget(this);

	qApp->installEventFilter(this);
	m_logo.setToolTip(window.windowTitle().toHtmlEscaped());
	connect(&window, &QWidget::windowTitleChanged, this,
			[this](const QString &title) { m_logo.setToolTip(title.toHtmlEscaped()); });
	connect(&m_minimize, &QToolButton::clicked, &window, &QWidget::showMinimized);
	connect(&m_maximize, &QToolButton::clicked, this, &TitleBar::toggleMaximized);
	connect(&m_close, &QToolButton::clicked, &window, &QWidget::close);
	updateControls();
}

void TitleBar::refreshIcons() {
	const QString custom = QLatin1String("skin:title-mark.svg");
	const QIcon logo(QFile::exists(custom) ? custom : QStringLiteral("skin:mumble.svg"));
	m_logo.setPixmap(logo.pixmap(QSize(24, 24), devicePixelRatioF()));
}

void TitleBar::applyWindowFlags(Qt::WindowFlags flags) {
	// Qt hides an existing window when the native frame changes. Preserve the
	// previous visibility, including startup and an intentional hide to tray.
	const bool visible = m_window.isVisible();
	m_window.setWindowFlags(flags);
	if (visible && m_window.isHidden()) {
		m_window.show();
	}
}

void TitleBar::setCustomDecoration(bool enabled) {
	if (enabled != m_custom) {
		const bool hidden = m_menu.isHidden();
		if (enabled) {
			m_rowLayout.insertWidget(1, &m_menu, 1, Qt::AlignVCenter);
		} else {
			m_layout.insertWidget(1, &m_menu);
		}
		m_menu.setVisible(!hidden);
	}
	m_menu.setSizePolicy(enabled ? QSizePolicy::Ignored : QSizePolicy::Preferred, QSizePolicy::Preferred);
	m_custom = enabled;
	m_menu.setNativeMenuBar(!enabled);
	m_row.setVisible(enabled);
	m_window.setMouseTracking(enabled);
	if (!enabled) {
		m_window.unsetCursor();
	}
	updateControls();
}

void TitleBar::setCompact(bool compact) {
	if (m_custom) {
		const int controls  = m_logo.width() + m_minimize.width() + m_maximize.width() + m_close.width();
		const bool collapse = compact || m_window.width() < m_menu.sizeHint().width() + controls + 64;
		m_menu.setMaximumWidth(qMax(1, m_menu.sizeHint().width()));
		m_menuButton.setVisible(collapse);
		m_menu.setVisible(!collapse);
	} else {
		m_menuButton.hide();
		m_menu.setMaximumWidth(QWIDGETSIZE_MAX);
	}
}

void TitleBar::toggleMaximized() {
	if (m_window.isMaximized()) {
		m_window.showNormal();
	} else {
		m_window.showMaximized();
	}
}

void TitleBar::updateControls() {
	const bool maximized = m_window.isMaximized();
	const QColor color   = palette().color(QPalette::WindowText);
	m_minimize.setIcon(controlIcon(Control::Minimize, color));
	m_maximize.setIcon(controlIcon(maximized ? Control::Restore : Control::Maximize, color));
	m_close.setIcon(controlIcon(Control::Close, color));
	m_maximize.setAccessibleName(maximized ? tr("Restore window") : tr("Maximize window"));
	m_maximize.setToolTip(maximized ? tr("Restore") : tr("Maximize"));
	// Keep the themed frame visible even when edge resizing is disabled.
	const int margin = m_custom ? 5 : 0;
	m_window.setContentsMargins(margin, 0, margin, margin);
}

Qt::Edges TitleBar::resizeEdges(const QPoint &position) const {
	Qt::Edges edges;
	if (position.x() < 5) {
		edges |= Qt::LeftEdge;
	} else if (position.x() >= m_window.width() - 5) {
		edges |= Qt::RightEdge;
	}
	if (position.y() < 5) {
		edges |= Qt::TopEdge;
	} else if (position.y() >= m_window.height() - 5) {
		edges |= Qt::BottomEdge;
	}
	return edges;
}

bool TitleBar::eventFilter(QObject *object, QEvent *event) {
	if ((object == &m_window && event->type() == QEvent::WindowStateChange)
		|| (object == this && event->type() == QEvent::PaletteChange)) {
		updateControls();
	}
	QWidget *widget = qobject_cast< QWidget * >(object);
	// A gap between two menu actions can propagate its press to the drag row.
	if (m_custom && (object == &m_row || object == &m_menu)
		&& (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) && m_menu.isVisible()) {
		const auto pos = m_menu.mapFromGlobal(static_cast<QMouseEvent *>(event)->globalPosition().toPoint());
		if (pos.x() >= 0 && pos.x() < m_menu.width() && (object == &m_row || !m_menu.actionAt(pos)))
			return true;
	}
	if (!m_custom || !widget || widget->window() != &m_window) {
		return QWidget::eventFilter(object, event);
	}
	if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress) {
		QMouseEvent *mouse    = static_cast< QMouseEvent * >(event);
		const Qt::Edges edges = m_window.isMaximized() || m_window.isFullScreen()
									? Qt::Edges()
									: resizeEdges(m_window.mapFromGlobal(mouse->globalPosition().toPoint()));
		if (edges && mouse->button() == Qt::LeftButton && m_window.windowHandle()
			&& m_window.windowHandle()->startSystemResize(edges)) {
			return true;
		}
		if (event->type() == QEvent::MouseMove && mouse->buttons() == Qt::NoButton) {
			if (!edges) {
				m_window.unsetCursor();
			} else if (edges == (Qt::TopEdge | Qt::LeftEdge) || edges == (Qt::BottomEdge | Qt::RightEdge)) {
				m_window.setCursor(Qt::SizeFDiagCursor);
			} else if (edges == (Qt::TopEdge | Qt::RightEdge) || edges == (Qt::BottomEdge | Qt::LeftEdge)) {
				m_window.setCursor(Qt::SizeBDiagCursor);
			} else if (edges.testFlag(Qt::LeftEdge) || edges.testFlag(Qt::RightEdge)) {
				m_window.setCursor(Qt::SizeHorCursor);
			} else {
				m_window.setCursor(Qt::SizeVerCursor);
			}
		}
		if ((object == &m_row || object == &m_logo) && mouse->button() == Qt::LeftButton && m_window.windowHandle()) {
			return m_window.windowHandle()->startSystemMove();
		}
	} else if ((object == &m_row || object == &m_logo) && event->type() == QEvent::MouseButtonDblClick) {
		QMouseEvent *mouse = static_cast< QMouseEvent * >(event);
		if (mouse->button() == Qt::LeftButton) {
			toggleMaximized();
			return true;
		}
	}
	return QWidget::eventFilter(object, event);
}
