// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once
#include <QAbstractButton>
#include <QEvent>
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

namespace OutlineIcons {
inline constexpr char more[]   = "M5 11.2a.8 .8 0 1 0 0 1.6a.8 .8 0 1 0 0-1.6"
								 "M12 11.2a.8 .8 0 1 0 0 1.6a.8 .8 0 1 0 0-1.6"
								 "M19 11.2a.8 .8 0 1 0 0 1.6a.8 .8 0 1 0 0-1.6";
inline constexpr char pencil[] = "M4 16 16 4a2.83 2.83 0 0 1 4 4L8 20l-5 1zM14 6l4 4";

// Rasterized SVGs need a fresh tint when a live theme change reaches the button.
inline void bind(QAbstractButton *button, const QByteArray &path, int side,
				 QPalette::ColorRole role = QPalette::WindowText) {
	class Tint final : public QObject {
		const QByteArray m_path;
		const QPalette::ColorRole m_role;
		QColor m_color;

		void refresh(QAbstractButton *target) {
			const auto color = target->palette().color(QPalette::Active, m_role);
			if (color != m_color) {
				m_color = color;
				target->setIcon(outlineIcon(m_path, color));
			}
		}

		bool eventFilter(QObject *watched, QEvent *event) override {
			if (event->type() == QEvent::PaletteChange)
				refresh(static_cast< QAbstractButton * >(watched));
			return false;
		}

	public:
		Tint(QAbstractButton *target, const QByteArray &shape, QPalette::ColorRole tint)
			: QObject(target), m_path(shape), m_role(tint) {
			refresh(target);
			target->installEventFilter(this);
		}
	};
	button->setIconSize(QSize(side, side));
	new Tint(button, path, role);
}
} // namespace OutlineIcons
