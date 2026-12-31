// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "WidgetMotion.h"
#include <QCheckBox>

class SettingsSwitch final : public QCheckBox {
public:
	explicit SettingsSwitch(const QString &title) : SettingsSwitch() { setText(title); }
	explicit SettingsSwitch(QWidget *parent = nullptr) : QCheckBox(parent) {
		QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Preferred);
		policy.setHeightForWidth(true);
		setSizePolicy(policy);
		auto f = font();
		f.setPixelSize(15);
		setFont(f);
		new WidgetMotion::ControlFeedback(this);
		setCursor(Qt::PointingHandCursor);
		connect(this, &QCheckBox::toggled, this, [this](bool on) {
			m_motion.stop();
			if (!isVisible()) {
				m_position = on ? 1.0 : 0.0;
				return;
			}
			m_motion.setDuration(style()->styleHint(QStyle::SH_Widget_Animate) ? 160 : 0);
			m_motion.setStartValue(m_position);
			m_motion.setEndValue(on ? 1. : 0.);
			m_motion.setEasingCurve(QEasingCurve::OutCubic);
			m_motion.start();
		});
		connect(&m_motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			m_position = v.toReal();
			update();
		});
	}

	QSize minimumSizeHint() const override { return QSize(96, 44); }
	QSize sizeHint() const override { return QSize(260, 44); }
	int heightForWidth(int w) const override {
		return qMax(44, fontMetrics()
								.boundingRect(QRect(0, 0, qMax(1, w - 52), 1000),
											  Qt::TextWordWrap | Qt::TextHideMnemonic, text())
								.height()
							+ 16);
	}

protected:
	bool hitButton(const QPoint &point) const override { return rect().contains(point); }
	void paintEvent(QPaintEvent *) override {
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		if (!isEnabled())
			painter.setOpacity(.5);
		painter.setPen(palette().windowText().color());
		painter.drawText(QStyle::visualRect(layoutDirection(), rect(), rect().adjusted(0, 0, -52, 0)),
						 Qt::AlignVCenter | Qt::TextWordWrap | Qt::TextHideMnemonic, text());
		const int x          = isRightToLeft() ? 0 : width() - 35;
		const int y          = (height() - 20) / 2;
		const qreal position = isRightToLeft() ? 1. - m_position : m_position;
		painter.setPen(Qt::NoPen);
		const auto off = palette().mid().color();
		const auto on  = palette().highlight().color();
		const auto mix = [this](int a, int b) { return qRound(a + m_position * (b - a)); };
		const QColor track(mix(off.red(), on.red()), mix(off.green(), on.green()), mix(off.blue(), on.blue()));
		painter.setBrush(track);
		painter.drawRoundedRect(x, y, 35, 20, 10, 10);
		painter.setBrush(track.lightness() > 160 ? QColor(35, 38, 47) : QColor(Qt::white));
		painter.drawEllipse(QRectF(x + 3 + 15 * position, y + 3, 14, 14));
		if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange)) {
			painter.setPen(palette().highlight().color());
			painter.drawLine(0, height() - 1, width(), height() - 1);
		}
	}

private:
	QVariantAnimation m_motion;
	qreal m_position = 0;
};
