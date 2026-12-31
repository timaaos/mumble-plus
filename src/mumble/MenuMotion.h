// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPropertyAnimation>
#include <QStyle>

namespace MenuMotion {
// Draw feedback above the native action without replacing menu hit testing,
// shortcuts, submenu timers or embedded widgets.
class Highlight final : public QWidget {
	QVariantAnimation fade;
	QRect target;

public:
	explicit Highlight(QWidget *owner) : QWidget(owner) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setFocusPolicy(Qt::NoFocus);
		hide();
		fade.setEasingCurve(QEasingCurve::OutCubic);
		connect(&fade, &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(&fade, &QVariantAnimation::finished, this, [this] {
			if (target.isEmpty())
				hide();
		});
	}
	void follow(QRect area) {
		if (area == target)
			return;
		target = area;
		fade.stop();
		if (!area.isEmpty()) {
			setGeometry(area.adjusted(3, 1, -3, -1));
			show();
			raise();
		}
		fade.setDuration(110);
		fade.setStartValue(area.isEmpty() ? fade.currentValue().toReal() : 0.);
		fade.setEndValue(area.isEmpty() ? 0. : 1.);
		fade.start();
	}
	void reset() {
		fade.stop();
		target = {};
		hide();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		auto tint = palette().highlight().color();
		tint.setAlpha(qRound(26 * fade.currentValue().toReal()));
		p.setBrush(tint);
		p.setPen(Qt::NoPen);
		p.drawRoundedRect(rect(), 6, 6);
	}
};

class Feedback final : public QObject {
	QMenu *menu;
	QMenuBar *bar;
	Highlight *highlight;
	QVariantAnimation opening;
	QRegion savedMask;
	QPixmap snapshot;
	QList< QPointer< QWidget > > embedded;
	bool fromRight = false, fromBottom = false;
	// Release popup focus immediately. A passive snapshot can finish fading
	// inside the owning window without another native popup or mouse grab.
	void fadeOut() {
		if (!menu->isVisible() || !menu->style()->styleHint(QStyle::SH_Widget_Animate))
			return;
		auto *owner = menu->parentWidget();
		while (owner && qobject_cast< QMenu * >(owner->window()))
			owner = owner->window()->parentWidget();
		if (!owner || !owner->isVisible())
			return;
		auto *host = owner->window();
		const QRect bounds(host->mapFromGlobal(menu->mapToGlobal(QPoint())), menu->size());
		if (!host->rect().contains(bounds))
			return;
		auto *copy = new QLabel(host);
		copy->setAttribute(Qt::WA_TransparentForMouseEvents);
		copy->setStyleSheet(QStringLiteral("background:transparent; border:none; padding:0; margin:0;"));
		copy->setPixmap(menu->grab());
		copy->setGeometry(bounds);
		copy->setMask(menu->mask());
		auto *effect = new QGraphicsOpacityEffect(copy);
		copy->setGraphicsEffect(effect);
		auto *fade = new QPropertyAnimation(effect, "opacity", copy);
		fade->setDuration(100);
		fade->setStartValue(menu->windowOpacity());
		fade->setEndValue(0.);
		fade->setEasingCurve(QEasingCurve::OutCubic);
		connect(fade, &QPropertyAnimation::finished, copy, &QObject::deleteLater);
		copy->show();
		fade->start();
	}
	void roundCorners() {
		QPainterPath clip;
		clip.addRoundedRect(QRectF(menu->rect()), 9, 9);
		QRegion region(clip.toFillPolygon().toPolygon());
		menu->setMask(savedMask.isEmpty() ? region : region.intersected(savedMask));
	}
	void finishOpening() {
		opening.stop();
		for (const auto &widget : embedded)
			if (widget)
				widget->removeEventFilter(this);
		embedded.clear();
		snapshot = {};
		menu->update();
	}
	void startOpening() {
		savedMask = menu->mask();
		roundCorners();
		if (!menu->style()->styleHint(QStyle::SH_Widget_Animate))
			return;
		const auto anchor = menu->mapFromGlobal(QCursor::pos());
		fromRight         = anchor.x() > menu->width() / 2;
		fromBottom        = anchor.y() > menu->height() / 2;
		snapshot          = menu->grab();
		if (snapshot.isNull())
			return;
		// The snapshot includes the user-volume slider. Suppress duplicate
		// live painting while it scales, without hiding or moving the controls.
		for (auto *widget : menu->findChildren< QWidget * >()) {
			if (widget->window() == menu && widget->isVisible()) {
				embedded.append(widget);
				widget->installEventFilter(this);
			}
		}
		opening.start();
	}
	void paintOpening() {
		// Render one cached frame in logical coordinates. Changing the actual
		// popup geometry would force a layout and reposition on each frame.
		const qreal t       = opening.currentValue().toReal();
		const qreal scale   = .62 + .38 * t;
		const QSizeF extent = QSizeF(menu->size()) * scale;
		const QRectF bounds(fromRight ? menu->width() - extent.width() : 0.,
							fromBottom ? menu->height() - extent.height() : 0., extent.width(), extent.height());
		QPainter painter(menu);
		painter.setCompositionMode(QPainter::CompositionMode_Source);
		painter.fillRect(menu->rect(), Qt::transparent);
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.setOpacity(.12 + .88 * t);
		painter.drawPixmap(bounds, snapshot, QRectF(snapshot.rect()));
	}

public:
	explicit Feedback(QWidget *owner)
		: QObject(owner), menu(qobject_cast< QMenu * >(owner)), bar(qobject_cast< QMenuBar * >(owner)),
		  highlight(new Highlight(owner)) {
		owner->installEventFilter(this);
		if (menu)
			connect(menu, &QMenu::aboutToHide, this, &Feedback::fadeOut);
		opening.setStartValue(0.);
		opening.setEndValue(1.);
		opening.setDuration(140);
		opening.setEasingCurve(QEasingCurve::OutQuad);
		connect(&opening, &QVariantAnimation::valueChanged, this, [this] { menu->update(); });
		connect(&opening, &QVariantAnimation::finished, this, &Feedback::finishOpening);
	}

protected:
	bool eventFilter(QObject *object, QEvent *event) override {
		if (object != menu && object != bar) {
			if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::KeyPress)
				finishOpening();
			return event->type() == QEvent::Paint && !snapshot.isNull();
		}
		auto *owner = static_cast< QWidget * >(object);
		switch (event->type()) {
			case QEvent::Show:
				if (menu)
					startOpening();
				break;
			case QEvent::Paint:
				if (menu && !snapshot.isNull()) {
					paintOpening();
					return true;
				}
				break;
			case QEvent::Resize:
				if (menu && menu->isVisible()) {
					finishOpening();
					roundCorners();
				}
				break;
			case QEvent::Hide:
				highlight->reset();
				if (menu) {
					finishOpening();
					menu->setMask(savedMask);
				}
				break;
			case QEvent::MouseButtonPress:
				if (menu && !snapshot.isNull())
					finishOpening();
				break;
			case QEvent::MouseMove: {
				if (!snapshot.isNull() || !owner->style()->styleHint(QStyle::SH_Widget_Animate))
					break;
				auto pos     = static_cast< QMouseEvent * >(event)->pos();
				auto *action = menu ? menu->actionAt(pos) : bar->actionAt(pos);
				highlight->follow(action && action->isEnabled() && !action->isSeparator()
									  ? (menu ? menu->actionGeometry(action) : bar->actionGeometry(action))
									  : QRect());
				break;
			}
			case QEvent::KeyPress:
				if (menu && !snapshot.isNull())
					finishOpening();
				[[fallthrough]];
			case QEvent::Leave:
				highlight->follow({});
				break;
			default:
				break;
		}
		return false;
	}
};

class Installer final : public QObject {
public:
	explicit Installer(QWidget *owner) : QObject(owner) { qApp->installEventFilter(this); }

protected:
	bool eventFilter(QObject *object, QEvent *event) override {
		if (event->type() != QEvent::Polish && event->type() != QEvent::Show)
			return false;
		auto *menu = qobject_cast< QMenu * >(object);
		auto *bar  = qobject_cast< QMenuBar * >(object);
		if ((!menu && !bar) || (bar && bar->isNativeMenuBar()) || object->property("menuMotion").toBool())
			return false;
		object->setProperty("menuMotion", true);
		if (menu && !menu->testAttribute(Qt::WA_WState_Created))
			menu->setAttribute(Qt::WA_TranslucentBackground);
		new Feedback(static_cast< QWidget * >(object));
		return false;
	}
};
} // namespace MenuMotion
