// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.


#pragma once

#include "WidgetMotion.h"
#include <QCloseEvent>
#include <QComboBox>
#include <QGraphicsOpacityEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QLocale>
#include <QPointer>
#include <QSortFilterProxyModel>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

namespace SettingsChoice {
inline QString languageDetail(const QModelIndex &index) {
	const auto code = index.data(Qt::UserRole).toString();
	if (code.isEmpty())
		return {};
	return code == QLatin1String("eo") ? QStringLiteral("Esperanto")
									   : QLocale::languageToString(QLocale(code).language());
}
class Languages final : public QSortFilterProxyModel {
public:
	using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
	bool filterAcceptsRow(int row, const QModelIndex &parent) const override {
		return QSortFilterProxyModel::filterAcceptsRow(row, parent)
			   || languageDetail(sourceModel()->index(row, 0, parent)).contains(filterRegularExpression());
	}
};
class Option final : public QStyledItemDelegate {
public:
	Option(QComboBox *source, QObject *parent) : QStyledItemDelegate(parent), combo(source) {}

private:
	QPointer< QComboBox > combo;

public:
	QSize sizeHint(const QStyleOptionViewItem &o, const QModelIndex &index) const override {
		return QSize(100, qMax(42, o.fontMetrics.height() + 16)
							  + (dynamic_cast< const Languages * >(index.model()) ? 14 : 0));
	}
	void paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &index) const override {
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		const auto *proxy   = dynamic_cast< const Languages * >(index.model());
		const bool selected = combo && (proxy ? proxy->mapToSource(index) : index).row() == combo->currentIndex();
		auto ink            = o.palette.windowText().color();
		if (!(o.state & QStyle::State_Enabled))
			p->setOpacity(.45);
		if (o.state & (QStyle::State_MouseOver | QStyle::State_HasFocus)) {
			auto tint = ink;
			tint.setAlpha(16);
			p->setPen(Qt::NoPen);
			p->setBrush(tint);
			p->drawRoundedRect(o.rect.adjusted(6, 1, -6, -1), 7, 7);
			p->setBrush(Qt::NoBrush);
		}
		const auto accent = selected ? o.palette.highlight().color() : ink;
		const QPoint dot(o.direction == Qt::RightToLeft ? o.rect.right() - 27 : o.rect.left() + 27,
						 o.rect.center().y());
		p->setPen(QPen(accent, 1.6));
		p->drawEllipse(dot, 8, 8);
		if (selected) {
			p->setBrush(accent);
			p->drawEllipse(dot, 3, 3);
		}
		const auto area = QStyle::visualRect(o.direction, o.rect, o.rect.adjusted(52, 0, -20, 0));
		p->setPen(ink);
		const auto detail = dynamic_cast< const Languages * >(index.model()) ? languageDetail(index) : QString();
		const auto title  = index.data().toString();
		p->drawText(area.translated(0, detail.isEmpty() ? 0 : -10), Qt::AlignVCenter | Qt::AlignLeading,
					o.fontMetrics.elidedText(title, Qt::ElideRight, area.width()));
		if (!detail.isEmpty()) {
			p->setOpacity(.65);
			p->drawText(area.translated(0, 10), Qt::AlignVCenter | Qt::AlignLeading,
						o.fontMetrics.elidedText(detail, Qt::ElideRight, area.width()));
		}
		p->restore();
	}
};

// Keep the picker's lifetime and focus inside the existing settings panel.
class Picker final : public QWidget {
public:
	Picker(QWidget *panel, QComboBox *source, QWidget *origin, const QString &caption, const QString &search = {})
		: QWidget(panel), combo(source), row(origin) {
		setObjectName(QStringLiteral("settingsPicker"));
		setAttribute(Qt::WA_DeleteOnClose);
		setGeometry(panel->rect());
		panel->installEventFilter(this);
		card = new QFrame(this);
		card->setObjectName(QStringLiteral("choiceCard"));
		card->setStyleSheet(
			QStringLiteral("QFrame#choiceCard {background:palette(window); border-radius:12px;} QLabel "
						   "{background:transparent; color:palette(window-text);font-weight:600;font-size:16px;} "
						   "QListView {background:transparent; border:none; padding:0;font-size:14px;} "
						   "QScrollBar:vertical {width:5px;}"));
		auto *stack = new QVBoxLayout(card);
		stack->setContentsMargins(0, 14, 0, 12);
		auto *title = new QLabel(caption);
		title->setTextFormat(Qt::PlainText);
		title->setContentsMargins(18, 0, 18, 6);
		title->setWordWrap(true);
		stack->addWidget(title);
		list = new QListView;
		list->setAccessibleName(title->text());
		if (!search.isEmpty()) {
			query = new QLineEdit(card);
			query->setPlaceholderText(search);
			query->setClearButtonEnabled(true);
			query->setStyleSheet(QStringLiteral("QLineEdit {margin:2px 14px 6px; padding:8px 10px; border:none; "
												"border-radius:8px; background:palette(base); color:palette(text);}"));
			stack->addWidget(query);
			query->installEventFilter(this);
			languages = new Languages(list);
			languages->setSourceModel(combo->model());
			languages->setFilterCaseSensitivity(Qt::CaseInsensitive);
			list->setModel(languages);
			connect(query, &QLineEdit::textChanged, this, [this](const QString &text) {
				languages->setFilterFixedString(text.trimmed());
				const auto current = selectedIndex();
				list->setCurrentIndex(current.isValid() ? current : languages->index(0, 0));
				list->scrollTo(list->currentIndex());
			});
		} else
			list->setModel(combo->model());
		list->setModelColumn(combo->modelColumn());
		list->setCurrentIndex(selectedIndex());
		list->setEditTriggers(QAbstractItemView::NoEditTriggers);
		list->setItemDelegate(new Option(combo, list));
		list->setMouseTracking(true);
		list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		new WidgetMotion::WheelScroll(list);
		stack->addWidget(list);
		card->setMaximumSize(344,
							 qMin(440, 58 + qMin(combo->count(), 10) * qMax(42, list->fontMetrics().height() + 16)));
		if (languages)
			card->setMaximumSize(344, 540);
		card->setGraphicsEffect(opacity);
		motion.setStartValue(0.);
		motion.setEndValue(1.);
		motion.setEasingCurve(QEasingCurve::OutCubic);
		connect(&motion, &QVariantAnimation::valueChanged, this, [this](const QVariant &v) {
			progress = v.toReal();
			arrange();
		});
		connect(&motion, &QVariantAnimation::finished, this, [this] {
			if (closing)
				close();
			else
				opacity->setEnabled(false);
		});
		connect(list, &QListView::clicked, this, &Picker::select);
		list->installEventFilter(this);
		show();
		if (query)
			query->setFocus();
		else
			list->setFocus();
		list->scrollTo(list->currentIndex(), QAbstractItemView::PositionAtCenter);
		if (style()->styleHint(QStyle::SH_Widget_Animate)) {
			motion.setDuration(190);
			motion.start();
		} else {
			opacity->setEnabled(false);
			arrange();
		}
	}

protected:
	bool eventFilter(QObject *target, QEvent *event) override {
		if (target == parentWidget() && event->type() == QEvent::Resize) {
			setGeometry(parentWidget()->rect());
			arrange();
		}
		if ((target == list || target == query) && event->type() == QEvent::KeyPress) {
			const auto key = static_cast< QKeyEvent * >(event)->key();
			if (target == query && (key == Qt::Key_Down || key == Qt::Key_Up)) {
				list->setFocus();
				return true;
			}
			if (target == query && key == Qt::Key_Space)
				return false;
			if (key == Qt::Key_Escape) {
				close();
				return true;
			}
			if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space) {
				select(list->currentIndex());
				return true;
			}
			if (key == Qt::Key_Tab || key == Qt::Key_Backtab)
				return true;
		}
		return QWidget::eventFilter(target, event);
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.fillRect(rect(), QColor(0, 0, 0, qRound(120 * progress)));
	}
	void mousePressEvent(QMouseEvent *e) override {
		if (!childAt(e->pos()) && e->button() == Qt::LeftButton)
			close();
	}
	void closeEvent(QCloseEvent *e) override {
		if (progress > 0. && style()->styleHint(QStyle::SH_Widget_Animate)) {
			e->ignore();
			if (closing)
				return;
			closing = true;
			opacity->setEnabled(true);
			motion.stop();
			motion.setStartValue(progress);
			motion.setEndValue(0.);
			motion.setDuration(145);
			motion.start();
			return;
		}
		if (row)
			row->setFocus();
	}

private:
	void arrange() {
		const auto size = card->maximumSize().boundedTo(QSize(qMax(1, width() - 32), qMax(1, height() - 32)));
		card->setGeometry((width() - size.width()) / 2, (height() - size.height()) / 2 + qRound(10 * (1. - progress)),
						  size.width(), size.height());
		opacity->setOpacity(progress);
		update();
	}
	QModelIndex selectedIndex() const {
		if (!combo)
			return {};
		const auto source = combo->model()->index(combo->currentIndex(), combo->modelColumn(), combo->rootModelIndex());
		return languages ? languages->mapFromSource(source) : source;
	}
	void select(const QModelIndex &index) {
		if (closing || !combo)
			return;
		if (!index.isValid() || !(index.flags() & Qt::ItemIsEnabled) || !(index.flags() & Qt::ItemIsSelectable))
			return;
		const int selected = languages ? languages->mapToSource(index).row() : index.row();
		combo->setCurrentIndex(selected);
		emit combo->activated(selected);
		close();
	}
	QPointer< QComboBox > combo;
	QPointer< QWidget > row;
	Languages *languages = nullptr;
	QLineEdit *query     = nullptr;
	QFrame *card;
	QGraphicsOpacityEffect *opacity = new QGraphicsOpacityEffect;
	QVariantAnimation motion;
	qreal progress = 1.;
	bool closing   = false;
	QListView *list;
};

class Row final : public QPushButton {
public:
	Row(QWidget *panel, QComboBox *combo, QString title) : QPushButton(title.remove(QLatin1Char('&'))), source(combo) {
		setProperty("settingsChoice", true);
		setAutoDefault(false);
		setCursor(Qt::PointingHandCursor);
		setMinimumHeight(42);
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		setStyleSheet(QStringLiteral("QPushButton {background:transparent;border:none;padding:0;font-size:14px;}"));
		setEnabled(combo->isEnabled());
		setToolTip(combo->toolTip());
		setAccessibleDescription(combo->currentText());
		setMinimumWidth(75);
		combo->installEventFilter(this);
		connect(combo, &QComboBox::currentTextChanged, this, [this](const QString &value) {
			setAccessibleDescription(value);
			update();
		});
		connect(this, &QPushButton::clicked, this, [this, panel] {
			if (source->count() && !panel->findChild< QWidget * >(QStringLiteral("settingsPicker")))
				new Picker(panel, source, this, text().isEmpty() ? accessibleName() : text());
		});
		new WidgetMotion::ControlFeedback(this);
	}

protected:
	bool eventFilter(QObject *target, QEvent *event) override {
		if (target == source && event->type() == QEvent::EnabledChange)
			setEnabled(source->isEnabled());
		if (target == source && event->type() == QEvent::ToolTipChange)
			setToolTip(source->toolTip());
		return QPushButton::eventFilter(target, event);
	}
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setPen(palette().color(QPalette::Active, QPalette::WindowText));
		if (!isEnabled())
			p.setOpacity(.65);
		const int split   = qMin(fontMetrics().horizontalAdvance(text()) + 12, width() * 3 / 5);
		const QRect left  = QStyle::visualRect(layoutDirection(), rect(), QRect(0, 0, split, height()));
		const QRect right = QStyle::visualRect(layoutDirection(), rect(), QRect(split, 0, width() - split, height()));
		p.drawText(left, Qt::AlignLeading | Qt::AlignVCenter,
				   fontMetrics().elidedText(text(), Qt::ElideRight, split - 8));
		p.setOpacity(isEnabled() ? .85 : .55);
		p.drawText(right, Qt::AlignTrailing | Qt::AlignVCenter,
				   fontMetrics().elidedText(source->currentText(), Qt::ElideRight, right.width()));
		if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange))
			p.fillRect(0, height() - 2, width(), 2, palette().highlight());
	}

private:
	QComboBox *source;
};
} // namespace SettingsChoice
