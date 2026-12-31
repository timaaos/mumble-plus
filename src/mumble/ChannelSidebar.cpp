// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ChannelSidebar.h"
#include "Avatar.h"
#include "SkinColors.h"

#include <QApplication>
#include <QEvent>
#include <QIcon>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>

namespace {
void setupProfileControl(QToolButton *button) {
	button->setToolButtonStyle(Qt::ToolButtonIconOnly);
	button->setIconSize(QSize(20, 20));
	button->setFixedSize(32, 32);
	button->setAutoRaise(true);
	button->setCursor(Qt::PointingHandCursor);
	button->setMask(QRegion(button->rect(), QRegion::Ellipse));
	button->setStyleSheet(QStringLiteral(
		"QToolButton { background:transparent; border:none; border-radius:16px; padding:0; margin:0; }"
		"QToolButton::menu-indicator { width:0; height:0; image:none; }"));
}
} // namespace

QToolButton *ChannelSidebar::addSharingButton() {
	auto *button = new QToolButton(&m_panel);
	setupProfileControl(button);
	button->setPopupMode(QToolButton::InstantPopup);
	m_controls.insertWidget(3, button);
	return button;
}

ChannelSidebar::ChannelSidebar(QTreeView &users, QAction &mute, QAction &deafen, QAction &settings, QWidget *parent)
	: ChannelSidebar(&users, mute, deafen, settings, parent) {
}

ChannelSidebar::ChannelSidebar(QTreeView *users, QAction &mute, QAction &deafen, QAction &settings, QWidget *parent)
	: QWidget(parent), m_viewport(users ? users->viewport() : nullptr), m_panel(this), m_edge(this), m_avatar(this),
	  m_name(&m_panel), m_status(&m_panel), m_mute(&m_panel), m_deafen(&m_panel), m_settings(&m_panel),
	  m_controls(&m_panel), m_layout(this) {
	setObjectName(QLatin1String("ChannelSidebar"));
	m_panel.setObjectName(QLatin1String("UserPanel"));
	m_panel.setMinimumHeight(52);
	m_panel.installEventFilter(this);
	if (m_viewport)
		m_viewport->installEventFilter(this);
	m_edge.setAttribute(Qt::WA_TransparentForMouseEvents);
	m_edge.installEventFilter(this);
	m_avatar.setObjectName(QLatin1String("ProfilePicture"));
	m_avatar.setFixedSize(66, 66);
	m_avatar.setIconSize(QSize(60, 60));
	m_avatar.setAutoRaise(true);
	m_avatar.setCursor(Qt::PointingHandCursor);
	m_avatar.setStyleSheet(QStringLiteral("QToolButton#ProfilePicture { background: transparent; border: none; padding: 0; }"));
	QPainterPath clip;
	clip.addRoundedRect(QRectF(m_avatar.rect().adjusted(3, 3, -3, -3)), 6, 6);
	m_avatar.setMask(QRegion(clip.toFillPolygon().toPolygon()));
	m_avatar.setToolTip(tr("Switch or edit profile"));
	m_avatar.setAccessibleName(m_avatar.toolTip());
	connect(&m_avatar, &QToolButton::clicked, this, &ChannelSidebar::editProfileRequested);
	setAvatar({});
	for (QLabel *label : { &m_name, &m_status }) {
		label->setTextFormat(Qt::PlainText);
		label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		m_labels.addWidget(label);
	}
	QFont nameFont = m_name.font();
	nameFont.setBold(true);
	m_name.setFont(nameFont);
	m_name.setCursor(Qt::PointingHandCursor);
	m_name.installEventFilter(this);
	m_status.setCursor(Qt::PointingHandCursor);
	m_status.installEventFilter(this);
	m_status.setObjectName(QLatin1String("UserPanelStatus"));
	m_labels.setSpacing(1);
	m_labels.setAlignment(Qt::AlignVCenter);
	m_labels.setContentsMargins(0, 0, 0, 0);
	m_mute.setDefaultAction(&mute);
	m_deafen.setDefaultAction(&deafen);
	m_settings.setDefaultAction(&settings);
	for (QToolButton *button : { &m_mute, &m_deafen, &m_settings })
		setupProfileControl(button);
	m_controls.setContentsMargins(8 + m_avatar.width() + 4, 6, 4, 6);
	m_controls.setSpacing(0);
	m_controls.addLayout(&m_labels, 1);
	m_controls.addWidget(&m_mute);
	m_controls.addWidget(&m_deafen);
	m_controls.addWidget(&m_settings);
	m_layout.setContentsMargins(0, 0, 0, 0);
	m_layout.setSpacing(0);
	if (users) {
		m_layout.addWidget(users, 1);
	} else {
		m_layout.addStretch(1);
		setFixedHeight(profileHeight() + ProfileClearance);
	}
	m_layout.addWidget(&m_panel);
	m_edge.raise();
	m_avatar.raise();
	setUser(tr("You"), tr("Disconnected"));
}

void ChannelSidebar::updateViewportMask() {
	if (!m_viewport) {
		return;
	}
	if (!m_rounded || m_viewport->size().isEmpty()) {
		m_viewport->clearMask();
		return;
	}
	// Qt paints row backgrounds in a child viewport, outside the stylesheet's
	// rounded frame. Clip the entire viewport, including the branch column.
	QPainterPath path;
	QRectF bounds(m_viewport->rect());
	if (auto *tree = qobject_cast< QTreeView * >(m_viewport->parentWidget())) {
		if (tree->verticalScrollBar()->isVisible())
			bounds.adjust(layoutDirection() == Qt::RightToLeft ? -9 : 0, 0,
						  layoutDirection() == Qt::RightToLeft ? 0 : 9, 0);
	}
	path.addRoundedRect(bounds, 9, 9);
	m_viewport->setMask(QRegion(path.toFillPolygon().toPolygon()));
}

bool ChannelSidebar::eventFilter(QObject *object, QEvent *event) {
	if ((object == &m_name || object == &m_status) && event->type() == QEvent::Paint) {
		auto *label = static_cast< QLabel * >(object);
		const auto text = label->text();
		const int width = label->contentsRect().width();
		if (width <= 0 || label->fontMetrics().horizontalAdvance(text) <= width)
			return false;

		// Fit short overflows without changing the row height. Fade only the
		// trailing edge of longer names and keep the full text accessible.
		QPainter painter(label);
		QFont font = label->font();
		const int pixels = label->fontInfo().pixelSize();
		font.setPixelSize(qMax(1, qRound(pixels * 0.88)));
		painter.setFont(font);
		const QColor color = label->palette().color(label->foregroundRole());
		if (painter.fontMetrics().horizontalAdvance(text) > width) {
			const bool rtl = label->layoutDirection() == Qt::RightToLeft;
			QLinearGradient fade(rtl ? width : 0, 0, rtl ? 0 : width, 0);
			fade.setColorAt(qMax(0.0, 1.0 - 16.0 / width), color);
			QColor end = color;
			end.setAlpha(0);
			fade.setColorAt(1, end);
			painter.setPen(QPen(QBrush(fade), 1));
		} else {
			painter.setPen(color);
		}
		painter.drawText(label->contentsRect(), Qt::AlignLeading | Qt::AlignVCenter | Qt::TextSingleLine, text);
		return true;
	}
	if (object == m_viewport && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
		updateViewportMask();
	}
	if ((object == &m_name || object == &m_status) && event->type() == QEvent::MouseButtonRelease
		&& static_cast< QMouseEvent * >(event)->button() == Qt::LeftButton) {
		emit editProfileRequested();
		return true;
	}
	if (object == &m_panel && event->type() == QEvent::Paint) {
		QPainter painter(&m_panel);
		painter.fillRect(m_panel.rect(), SkinColors::window.isValid() ? QBrush(SkinColors::window)
																	 : window()->palette().window());
		return true;
	}
	if (object == &m_edge && event->type() == QEvent::Paint) {
		// Cover the adjacent tree frame with a continuous contour around the avatar.
		QPainter painter(&m_edge);
		painter.setRenderHint(QPainter::Antialiasing);
		const int w = m_edge.width();
		const int h = ProfileClearance;
		if (layoutDirection() == Qt::RightToLeft) {
			painter.translate(w, 0);
			painter.scale(-1, 1);
		}
		QPainterPath shape;
		shape.moveTo(0, h);
		shape.lineTo(0, 0);
		shape.quadTo(0, CornerRadius, CornerRadius, CornerRadius);
		const int shoulder = 8 + m_avatar.width() + 2;
		constexpr int bend = 6;
		shape.lineTo(shoulder - bend, CornerRadius);
		shape.quadTo(shoulder, CornerRadius, shoulder, CornerRadius + bend);
		shape.lineTo(shoulder, h - 2 - bend);
		shape.quadTo(shoulder, h - 2, shoulder + bend, h - 2);
		// The server details pane ends at this strip. Extend its background
		// under the same shoulder that overlays the channel tree.
		if (!m_viewport)
			painter.fillRect(0, 0, w, h, QApplication::palette().base());
		shape.lineTo(w - 14, h - 2);
		shape.quadTo(w, h - 2, w, h - 16);
		shape.lineTo(w, m_edge.height());
		shape.lineTo(0, m_edge.height());
		shape.closeSubpath();
		painter.fillPath(shape,
						 SkinColors::window.isValid() ? QBrush(SkinColors::window) : window()->palette().window());
		return true;
	}
	if (object == &m_panel
		&& (event->type() == QEvent::Move || event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
		const int x = layoutDirection() == Qt::RightToLeft ? m_panel.width() - m_avatar.width() - 8 : 8;
		const int y = m_profileAtTop ? (m_panel.height() - m_avatar.height()) / 2 : -AvatarOverhang;
		m_avatar.move(x, m_panel.y() + y);
		m_edge.setGeometry(0, m_panel.y() - ProfileClearance, m_panel.width(), ProfileClearance);
	}
	return QWidget::eventFilter(object, event);
}

void ChannelSidebar::setProfileAtTop(bool top) {
	if (m_profileAtTop == top) {
		return;
	}
	m_profileAtTop = top;
	m_panel.setMinimumHeight(top ? m_avatar.height() + 10 : 52);
	if (!m_viewport)
		setFixedHeight(profileHeight() + (top ? 0 : ProfileClearance));
	m_edge.setVisible(!top && !m_panel.isHidden());
	m_layout.setDirection(top ? QBoxLayout::BottomToTop : QBoxLayout::TopToBottom);
	m_edge.update();
}

void ChannelSidebar::setAvatar(const QIcon &icon) {
	m_avatar.setIcon(icon.isNull() ? Avatar::displayIcon({}) : icon);
}

void ChannelSidebar::setUser(const QString &name, const QString &status) {
	m_name.setText(name);
	m_name.setToolTip(name.toHtmlEscaped());
	m_status.setVisible(!status.isEmpty());
	m_status.setText(status);
	m_status.setToolTip(status.toHtmlEscaped());
}

void ChannelSidebar::setSidebarLayout(bool enabled, bool minimal) {
	m_rounded = enabled && !minimal;
	updateViewportMask();
	setMinimumWidth(enabled && !minimal ? 260 : 0);
	setMaximumWidth(enabled && !minimal ? 380 : QWIDGETSIZE_MAX);
	m_panel.setVisible(!minimal);
	m_edge.setVisible(!minimal && !m_profileAtTop);
	m_avatar.setVisible(!minimal);
}
