// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once
#include <QAbstractItemView>
#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QStyle>
#include <QTabBar>
#include <QToolButton>
#include <QVariantAnimation>
#include <cmath>

namespace WidgetMotion {
// This child paints only the active row. Input, focus and accessibility stay
// with the native control, including when a press is dragged off the button.
class ControlFeedback final : public QWidget {
public:
	explicit ControlFeedback(QWidget *target, QAbstractItemView *list = nullptr) : QWidget(target), m_list(list) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		setFocusPolicy(Qt::NoFocus);
		hide();
		target->setMouseTracking(true);
		target->setProperty("motionFeedback", true);
		target->installEventFilter(this);
		for (auto *motion : { &m_hover, &m_spread, &m_fade }) {
			motion->setEasingCurve(QEasingCurve::OutCubic);
			connect(motion, &QVariantAnimation::valueChanged, this, [this]() { update(); });
		}
		connect(&m_hover, &QVariantAnimation::finished, this, [this]() {
			if (!m_inside && !m_pressed)
				hide();
		});
		connect(&m_fade, &QVariantAnimation::finished, this, [this]() {
			m_pressed = false;
			if (!m_inside)
				hide();
			else
				update();
		});
		if (list) {
			for (auto *bar : { list->verticalScrollBar(), list->horizontalScrollBar() })
				connect(bar, &QScrollBar::valueChanged, this, [this]() { reset(); });
		}
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override {
		switch (event->type()) {
			case QEvent::MouseMove:
			case QEvent::MouseButtonPress: {
				auto *mouse      = static_cast< QMouseEvent * >(event);
				const QPoint pos = mouse->position().toPoint();
				if (!parentWidget()->isEnabled())
					break;
				QRect bounds = parentWidget()->rect();
				if (m_list) {
					const auto item = m_list->indexAt(pos);
					if (!item.isValid()) {
						leave();
						break;
					}
					bounds = m_list->visualRect(item);
					if (m_list->objectName() == QStringLiteral("qlwIcons") && bounds.height() > 46 && item.row() != 0)
						bounds.setTop(bounds.bottom() - 45);
				}
				if (!bounds.contains(pos)) {
					leave();
					break;
				}
				if (m_list && m_inside && !m_pressed && isVisible() && bounds != geometry()) {
					// Keep the current opacity across adjacent rows instead of flashing back to zero.
					setGeometry(bounds);
				} else if (!isVisible() || bounds != geometry()) {
					reset();
					setGeometry(bounds);
					show();
					raise();
				}
				if (!m_inside) {
					m_inside = true;
					tween(m_hover, m_hover.state() == QAbstractAnimation::Running ? m_hover.currentValue().toReal() : 0,
						  1, 120);
				}
				if (event->type() == QEvent::MouseButtonPress && mouse->button() == Qt::LeftButton) {
					m_origin  = pos - bounds.topLeft();
					m_pressed = true;
					m_spread.setEasingCurve(QEasingCurve::OutQuint);
					m_fade.stop();
					tween(m_spread, 0, 1, 320);
				}
				break;
			}
			case QEvent::Leave:
				leave();
				break;
			case QEvent::MouseButtonRelease:
			case QEvent::UngrabMouse:
				release();
				break;
			case QEvent::EnabledChange:
			case QEvent::Hide:
			case QEvent::Resize:
				reset();
				break;
			default:
				break;
		}
		return false;
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		const qreal radius = m_list ? 0 : qMin(10, height() / 2);
		QPainterPath clip;
		if (parentWidget()->property("roundControl").toBool())
			clip.addEllipse(QRectF(rect()));
		else
			clip.addRoundedRect(QRectF(rect()), radius, radius);
		p.setClipPath(clip);
		QColor ink = palette().windowText().color();
		ink.setAlphaF(static_cast< float >(.075 * m_hover.currentValue().toReal()));
		p.fillRect(rect(), ink);
		if (!m_pressed)
			return;
		const qreal opacity = m_fade.state() == QAbstractAnimation::Running ? m_fade.currentValue().toReal() : 1;
		ink.setAlphaF(static_cast< float >(.13 * opacity));
		const qreal reach =
			std::hypot(qMax(m_origin.x(), width() - m_origin.x()), qMax(m_origin.y(), height() - m_origin.y()));
		const qreal ripple = reach * m_spread.currentValue().toReal();
		p.setPen(Qt::NoPen);
		p.setBrush(ink);
		p.drawEllipse(QPointF(m_origin), ripple, ripple);
	}

private:
	void tween(QVariantAnimation &motion, qreal from, qreal to, int duration) {
		motion.stop();
		motion.setStartValue(from);
		motion.setEndValue(to);
		motion.setDuration(style()->styleHint(QStyle::SH_Widget_Animate) ? duration : 0);
		motion.start();
	}
	void release() {
		if (m_pressed && m_fade.state() != QAbstractAnimation::Running)
			tween(m_fade, 1, 0, 210);
	}
	void leave() {
		if (m_inside) {
			m_inside = false;
			tween(m_hover, m_hover.currentValue().toReal(), 0, 140);
		}
		release();
	}
	void reset() {
		m_hover.stop();
		m_spread.stop();
		m_fade.stop();
		m_inside = m_pressed = false;

		hide();
	}
	QAbstractItemView *m_list;
	QPoint m_origin;
	QVariantAnimation m_hover, m_spread, m_fade;
	bool m_inside = false, m_pressed = false;
};

// Only interpolate discrete mouse-wheel steps. Native pixel scrolling already
// includes the platform's acceleration and momentum.
class WheelScroll final : public QObject {
public:
	explicit WheelScroll(QAbstractScrollArea *area) : QObject(area), bar(area->verticalScrollBar()) {
		area->viewport()->installEventFilter(this);
		motion.setDuration(150);
		motion.setEasingCurve(QEasingCurve::OutCubic);
		connect(&motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			if (motion.state() != QAbstractAnimation::Running)
				return;
			last = v.toInt();
			bar->setValue(last);
		});
		connect(bar, &QScrollBar::valueChanged, this, [this](int v) {
			if (v != last)
				motion.stop();
		});
		connect(bar, &QScrollBar::sliderPressed, &motion, &QVariantAnimation::stop);
		connect(bar, &QScrollBar::rangeChanged, &motion, &QVariantAnimation::stop);
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override {
		if (event->type() == QEvent::Hide || event->type() == QEvent::MouseButtonPress)
			motion.stop();
		if (event->type() != QEvent::Wheel)
			return false;
		auto *wheel     = static_cast< QWheelEvent * >(event);
		const int delta = wheel->angleDelta().y();
		if (!wheel->pixelDelta().isNull() || wheel->phase() != Qt::NoScrollPhase || wheel->modifiers() != Qt::NoModifier
			|| !delta || delta % 120 || wheel->angleDelta().x() || !bar->isEnabled()
			|| !bar->style()->styleHint(QStyle::SH_Widget_Animate)) {
			motion.stop();
			return false;
		}
		const int step = qMin(bar->pageStep(), bar->singleStep() * QApplication::wheelScrollLines());
		int origin     = bar->value();
		if (motion.state() == QAbstractAnimation::Running && ((target > origin) == (delta < 0)))
			origin = target;
		motion.stop();
		target = qBound(bar->minimum(), origin - step * (delta / 120), bar->maximum());
		if (target == bar->value())
			return false;
		last = bar->value();
		motion.setStartValue(last);
		motion.setEndValue(target);
		motion.start();
		wheel->accept();

		return true;
	}

private:
	QScrollBar *bar;
	QVariantAnimation motion;
	int last = 0, target = 0;
};

// A narrow accent animates independently of the editor and never changes
// its layout, text selection or input-method focus.
class FocusLine final : public QWidget {
public:
	explicit FocusLine(QWidget *editor) : QWidget(editor) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		editor->installEventFilter(this);
		motion.setEasingCurve(QEasingCurve::OutCubic);
		connect(&motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			fraction = v.toReal();
			update();
		});
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override {
		switch (event->type()) {
			case QEvent::Resize:
			case QEvent::Show:
				setGeometry(10, parentWidget()->height() - 3, qMax(0, parentWidget()->width() - 20), 2);
				raise();
				break;
			case QEvent::FocusIn:
			case QEvent::FocusOut:
				motion.stop();
				motion.setDuration(style()->styleHint(QStyle::SH_Widget_Animate) ? 160 : 0);
				motion.setStartValue(fraction);
				motion.setEndValue(event->type() == QEvent::FocusIn ? 1. : 0.);
				motion.start();
				break;
			case QEvent::Hide:
				motion.stop();
				fraction = 0;
				break;
			default:
				break;
		}
		return false;
	}
	void paintEvent(QPaintEvent *) override {
		const int span = qRound(width() * fraction);
		QPainter p(this);
		p.fillRect((width() - span) / 2, 0, span, height(), palette().highlight());
	}

private:
	QVariantAnimation motion;
	qreal fraction = 0;
};

class TabIndicator final : public QWidget {
public:
	explicit TabIndicator(QTabBar *tabs) : QWidget(tabs), bar(tabs) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		bar->installEventFilter(this);
		motion.setDuration(185);
		motion.setEasingCurve(QEasingCurve::OutCubic);
		connect(&motion, &QVariantAnimation::valueChanged, this,
				[this](const QVariant &v) { setGeometry(v.toRect()); });
		connect(bar, &QTabBar::currentChanged, this, [this]() { place(true); });
		place(false);
	}

protected:
	bool eventFilter(QObject *, QEvent *event) override {
		switch (event->type()) {
			case QEvent::DynamicPropertyChange:
				if (static_cast< QDynamicPropertyChangeEvent * >(event)->propertyName() != "folded")
					break;
				[[fallthrough]];
			case QEvent::Resize:
			case QEvent::Show:
			case QEvent::LayoutDirectionChange:
				place(false);
				break;
			case QEvent::Hide:
				motion.stop();
				break;
			default:
				break;
		}
		return false;
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setPen(Qt::NoPen);
		p.setBrush(bar->palette().highlight());
		p.drawRoundedRect(rect(), 1.5, 1.5);
	}

private:
	void place(bool animate) {
		motion.stop();
		const auto tab = bar->tabRect(bar->currentIndex());
		if (tab.isEmpty() || bar->property("folded").toBool()) {
			hide();
			return;
		}
		const int span = qMin(64, tab.width() / 2);
		const QRect dest(tab.center().x() - span / 2, tab.bottom() - 2, span, 3);
		if (animate && isVisible() && style()->styleHint(QStyle::SH_Widget_Animate)) {
			motion.setStartValue(geometry());
			motion.setEndValue(dest);
			motion.start();
		} else
			setGeometry(dest);
		show();
	}
	QTabBar *bar;
	QVariantAnimation motion;
};

// Keep the exit independent of the modal event loop. Only the small panel
// is captured, so chat and video underneath can keep painting normally.
class PanelExit final : public QWidget {
public:
	explicit PanelExit(QWidget *panel, QWidget *content = nullptr)
		: QWidget(panel->parentWidget()->parentWidget()), snapshot(panel->grab()), origin(panel->pos()),
		  outline(panel->mask()) {
		setObjectName(QStringLiteral("panelExit"));
		// QDialog::exec hides an embedded editor before returning. Restore its
		// visible portion in the snapshot without showing or refocusing it.
		if (content) {
			QPainter painter(&snapshot);
			const auto offset = content->mapTo(panel, QPoint());
			const auto visible = content->parentWidget()->rect().translated(-content->pos());
			painter.drawPixmap(offset + visible.topLeft(), content->grab(visible));
		}
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		setGeometry(panel->parentWidget()->geometry());
		fade.setDuration(150);
		fade.setStartValue(1.);
		fade.setEndValue(0.);
		fade.setEasingCurve(QEasingCurve::OutCubic);
		connect(&fade, &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(&fade, &QVariantAnimation::finished, this, &QObject::deleteLater);
		fade.start();
		show();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		const auto opacity = fade.currentValue().toReal();
		p.setOpacity(opacity);
		p.fillRect(rect(), QColor(0, 0, 0, 115));
		p.translate(origin + QPoint(0, qRound(7 * (1. - opacity))));
		if (!outline.isEmpty())
			p.setClipRegion(outline);
		p.drawPixmap(0, 0, snapshot);
	}

private:
	QPixmap snapshot;
	QPoint origin;
	QRegion outline;
	QVariantAnimation fade;
};

// Paint the scrim independently, without an opacity effect that would
// force the entire settings dialog into an offscreen buffer on every frame.
class Shade final : public QWidget {
public:
	explicit Shade(QWidget *host) : QWidget(host) {
		fade.setStartValue(0);
		fade.setEndValue(115);
		fade.setDuration(180);
		fade.setEasingCurve(QEasingCurve::OutCubic);
		connect(&fade, &QVariantAnimation::valueChanged, this, [this]() { update(); });
	}

protected:
	void showEvent(QShowEvent *) override {
		if (style()->styleHint(QStyle::SH_Widget_Animate))
			fade.start();
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.fillRect(rect(),
				   QColor(0, 0, 0, fade.state() == QAbstractAnimation::Running ? fade.currentValue().toInt() : 115));
	}

private:
	QVariantAnimation fade;
};

// Discover dynamically created toolbar, video and dialog buttons once, when
// they become visible. No frame timer or snapshots for idle controls.
class Buttons final : public QObject {
public:
	explicit Buttons(QWidget *owner) : QObject(owner) { qApp->installEventFilter(this); }

protected:
	bool eventFilter(QObject *target, QEvent *event) override {
		if (event->type() != QEvent::Show)
			return false;
		auto *button = qobject_cast< QAbstractButton * >(target);
		if (button && (qobject_cast< QToolButton * >(button) || qobject_cast< QPushButton * >(button))
			&& !button->property("motionFeedback").toBool() && !button->inherits("QDockWidgetTitleButton"))
			new ControlFeedback(button);
		return false;
	}
};
} // namespace WidgetMotion
