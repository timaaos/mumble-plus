// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license.

#pragma once
#include <QApplication>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QVariantAnimation>

class ClientUser;

class ProfileCard final : public QWidget {
public:
	static constexpr int BioRole = Qt::UserRole + 4;
	static bool display(QWidget *source, const QModelIndex &index, ClientUser *user, QPoint global, bool clicked);

	ProfileCard(QWidget *host, const QString &name, const QPixmap &portrait, const QPixmap &cover,
				const QString &action)
		: QWidget(host), avatar(portrait), banner(cover) {
		setObjectName(QStringLiteral("profileCard"));
		setAttribute(Qt::WA_DeleteOnClose);
		setFixedWidth(qMin(320, host->width()));
		auto *body = new QVBoxLayout(this);
		body->setContentsMargins(16, coverHeight() + 42, 16, 16);
		body->setSpacing(9);
		auto *title = new QLabel(this);
		title->setStyleSheet(QStringLiteral("background:transparent; font-size:19px; font-weight:bold; padding:0;"));
		title->setTextFormat(Qt::PlainText);
		title->setText(title->fontMetrics().elidedText(name, Qt::ElideRight, width() - 32));
		title->setToolTip(name.toHtmlEscaped());
		body->addWidget(title);
		bio = new QLabel(this);
		bio->setStyleSheet(QStringLiteral("background:transparent; padding:0;"));
		bio->setTextFormat(Qt::PlainText);
		bio->setWordWrap(true);
		bio->hide();
		body->addWidget(bio);
		button = new QPushButton(action, this);
		button->setMinimumHeight(36);
		button->setCursor(Qt::PointingHandCursor);
		button->setStyleSheet(
			QStringLiteral("QPushButton "
						   "{border:none;border-radius:8px;background:palette(highlight);color:palette(highlighted-"
						   "text);font-weight:bold;} QPushButton:hover {border:2px solid rgba(255,255,255,60);}"));
		body->addWidget(button);
		linger.setSingleShot(true);
		connect(&linger, &QTimer::timeout, this, &QWidget::close);
	}
	void setBio(QString text) {
		text = text.simplified();
		if (text.size() > 180) {
			text.truncate(text.at(179).isHighSurrogate() ? 179 : 180);
			text.append(QChar(0x2026));
		}
		bio->setText(text);
		bio->setVisible(!text.isEmpty());
		if (isVisible())
			place();
	}
	void present(QPoint global, bool clicked, const QRect &row = {}) {
		hoverRow = row;
		anchor = parentWidget()->mapFromGlobal(global);
		pinned = clicked;
		place();
		show();
		raise();
		qApp->installEventFilter(this);
		if (!clicked)
			linger.start(6500);
		if (!style()->styleHint(QStyle::SH_Widget_Animate))
			return;
		auto *effect = new QGraphicsOpacityEffect(this);
		setGraphicsEffect(effect);
		auto *motion = new QVariantAnimation(this);
		motion->setDuration(135);
		motion->setEasingCurve(QEasingCurve::OutCubic);
		motion->setStartValue(0.);
		motion->setEndValue(1.);
		connect(motion, &QVariantAnimation::valueChanged, this, [this, effect](const QVariant &value) {
			const auto t = value.toReal();
			effect->setOpacity(t);
			move(destination + QPoint(0, qRound((1. - t) * 7)));
		});
		connect(motion, &QVariantAnimation::finished, this, [this] { setGraphicsEffect(nullptr); });
		effect->setOpacity(0);
		motion->start(QAbstractAnimation::DeleteWhenStopped);
	}
	QPushButton *button;

private:
	int coverHeight() const { return banner.isNull() ? 60 : width() / 3; }
	void place() {
		layout()->activate();
		resize(width(),
			   qMin(parentWidget()->height(),
					(layout()->hasHeightForWidth() ? layout()->heightForWidth(width()) : sizeHint().height())));
		auto point = anchor + QPoint(12, -22);
		if (point.x() + width() > parentWidget()->width())
			point.setX(anchor.x() - width() - 12);
		destination = QPoint(qBound(0, point.x(), qMax(0, parentWidget()->width() - width())),
							 qBound(0, point.y(), qMax(0, parentWidget()->height() - height())));
		move(destination);
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		p.setRenderHint(QPainter::SmoothPixmapTransform);
		QPainterPath outline;
		outline.addRoundedRect(QRectF(rect()), 13, 13);
		p.setClipPath(outline);
		p.fillRect(rect(), palette().window());
		QRect cover(0, 0, width(), coverHeight());
		if (banner.isNull())
			p.fillRect(cover, palette().base());
		else
			p.drawPixmap(cover, banner);
		QRect photo(16, coverHeight() - 42, 76, 76);
		p.setPen(Qt::NoPen);
		p.setBrush(palette().window());
		p.drawRoundedRect(photo.adjusted(-4, -4, 4, 4), 15, 15);
		QPainterPath clip;
		clip.addRoundedRect(QRectF(photo), 11, 11);
		p.setClipPath(clip);
		p.drawPixmap(photo, avatar);
	}
	bool eventFilter(QObject *target, QEvent *event) override {
		if (!isVisible())
			return false;
		if (event->type() == QEvent::KeyPress && static_cast< QKeyEvent * >(event)->key() == Qt::Key_Escape) {
			close();
			return true;
		}
		if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseMove) {
			const auto global = static_cast< QMouseEvent * >(event)->globalPosition().toPoint();
			const auto pos = mapFromGlobal(global);
			if (rect().contains(pos) || (event->type() == QEvent::MouseMove && hoverRow.contains(global)))
				linger.stop();
			else if (event->type() == QEvent::MouseButtonPress)
				close();
			else if (!pinned && (mapToParent(pos) - anchor).manhattanLength() > 14
					 && (!linger.isActive() || linger.remainingTime() > 180))
				linger.start(180);
		}
		if (event->type() == QEvent::Wheel
			|| (target == parentWidget()
				&& (event->type() == QEvent::Resize || event->type() == QEvent::WindowDeactivate)))
			close();
		return false;
	}
	QPixmap avatar, banner;
	QLabel *bio;
	QTimer linger;
	QPersistentModelIndex identity;
	QRect hoverRow;
	QPoint anchor, destination;
	bool pinned = false;
};
