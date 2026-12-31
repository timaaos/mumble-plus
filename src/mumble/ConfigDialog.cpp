// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "ConfigDialog.h"
#include "SettingsChoice.h"
#include "SettingsSwitch.h"
#include "WidgetMotion.h"

#include "AudioInput.h"
#include "AudioOutput.h"
#include "AudioStats.h"
#include "Avatar.h"
#include "Global.h"

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGraphicsView>
#include <QGroupBox>
#include <QKeyEvent>
#include <QMenu>
#include <QPropertyAnimation>
#include <QRadioButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStyle>
#include <QtCore/QMutexLocker>
#include <QtGui/QScreen>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QPushButton>
#include <QtXml/QDomDocument>
#include <functional>


#include "LocalProfiles.h"
#include "Log.h"
#include "LookConfig.h"
#include "OutlineIcon.h"
#include "PanelStyle.h"
#include "ThemeGallery.h"
#include "Themes.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QSlider>
#include <QSpinBox>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>

namespace {
enum Category {
	Profile,
	Voice,
	Camera,
	Chat,
	Shortcuts,
	Appearance,
	Language,
	NetworkCategory,
	PluginsCategory,
	Advanced
};
// Keys used by ConfigRegistrar. Load expensive device and plugin pages only when opened.
enum Page {
	Input       = 1000,
	Output      = 1010,
	Interface   = 1100,
	Keys        = 1200,
	NetworkPage = 1300,
	Messages    = 4000,
	Extensions  = 5000
};

const char backPath[] = "M20 12H4m7-7-7 7 7 7";

const char closePath[]  = "M6 6l12 12M6 18 18 6";
const char searchPath[] = "M17 10a7 7 0 1 1-14 0 7 7 0 1 1 14 0m-2 5 6 6";
const char micPath[]    = "M9 5a3 3 0 0 1 6 0v6a3 3 0 0 1-6 0zM5 10v1a7 7 0 0 0 14 0v-1m-7 8v4m-4 0h8";
const char videoPath[]  = "M4 5h10q2 0 2 2v10q0 2-2 2H4q-2 0-2-2V7q0-2 2-2zM16 10l6-4v12l-6-4";
const char chatPath[]   = "M21 12a9 9 0 1 0-17 4l-1 5 5-1a9 9 0 0 0 13-8zM8 10h8m-8 4h5";
const char keysPath[]   = "M2 5h20v14H2zM6 9h.1M10 9h.1M14 9h.1M18 9h.1M6 12h.1M10 12h.1M14 12h.1M18 12h.1M8 15h8";
const char themePath[]  = "M21 12a9 9 0 1 0-9 9c5 0-2-6 4-6q5 0 5-3zM7 12h.2M9 8h.2M14 7h.2M17 11h.2";
const char globePath[]  = "M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M2 12h20M12 2q-9 10 0 20 9-10 0-20";
const char plugPath[]   = "M8 3v5m8-5v5M5 8h14v3a7 7 0 0 1-14 0zM12 18v4";
const char tunePath[]   = "M3 6h5m4 0h9M3 17h10m4 0h4M8 3v6h4V3zM13 14v6h4v-6z";
const char lockPath[]   = "M5 10h14v11H5zM8 10V7a4 4 0 0 1 8 0v3m-4 5v2";

// Paint both layers in a single pass. Only the snapshots move, so Qt doesn't
// relayout or repaint the settings controls on every animation tick.
class PageTransition final : public QWidget {
public:
	explicit PageTransition(QWidget *from, QWidget *parent) : QWidget(parent), m_from(from->grab()) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_OpaquePaintEvent);
	}
	void start(QWidget *to, int direction) {
		m_to        = to->grab();
		m_direction = direction;
		setGeometry(to->geometry());
		m_curve.setType(QEasingCurve::BezierSpline);
		m_curve.addCubicBezierSegment(QPointF(.2, .8), QPointF(.2, 1), QPointF(1, 1));
		m_motion.setDuration(220);
		m_motion.setStartValue(0);
		m_motion.setEndValue(220);
		connect(&m_motion, &QVariantAnimation::valueChanged, this, [this]() { update(); });
		connect(&m_motion, &QVariantAnimation::finished, this, [this]() {
			hide();
			deleteLater();
		});
		raise();
		show();
		m_motion.start();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		const qreal progress = m_curve.valueForProgress(m_motion.currentTime() / 220.0);
		const bool forward   = m_direction > 0;
		const qreal reveal   = forward ? progress : 1 - progress;
		const int edge       = qRound(width() * (1 - reveal));
		QPainter painter(this);
		painter.fillRect(rect(), palette().window());
		// The incoming page moves over the previous one. Clip the layers at
		// their shared edge so two sets of labels can never overlap.
		painter.setClipRect(QRect(0, 0, edge, height()));
		painter.drawPixmap(QPointF(-.22 * width() * reveal, 0), forward ? m_from : m_to);
		painter.fillRect(rect(), QColor(0, 0, 0, qRound(30 * reveal)));
		painter.setClipRect(QRect(edge, 0, width() - edge, height()));
		painter.drawPixmap(edge, 0, forward ? m_to : m_from);
	}

private:
	QVariantAnimation m_motion;
	QEasingCurve m_curve;
	QPixmap m_from, m_to;
	int m_direction = 1;
};

// Keep the exit independent of the modal event loop. Only the small panel
// is captured, so chat and video underneath can keep painting normally.
class SettingsExit final : public QWidget {
public:
	explicit SettingsExit(QWidget *panel)
		: QWidget(panel->parentWidget()->parentWidget()), snapshot(panel->grab()), origin(panel->pos()) {
		setAttribute(Qt::WA_TransparentForMouseEvents);
		setAttribute(Qt::WA_NoSystemBackground);
		setGeometry(parentWidget()->rect());
		fade.setDuration(150);
		fade.setStartValue(1.);
		fade.setEndValue(0.);
		fade.setEasingCurve(QEasingCurve::OutCubic);
		connect(&fade, &QVariantAnimation::valueChanged, this, [this] { update(); });
		connect(&fade, &QVariantAnimation::finished, this, &QObject::deleteLater);
		show();
		fade.start();
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		const auto opacity = fade.currentValue().toReal();
		p.setOpacity(opacity);
		p.fillRect(rect(), QColor(0, 0, 0, 115));
		p.drawPixmap(origin + QPoint(0, qRound(7 * (1. - opacity))), snapshot);
	}

private:
	QPixmap snapshot;
	QPoint origin;
	QVariantAnimation fade;
};

void fadeSettings(QWidget *panel) {
	if (panel->isVisible() && panel->style()->styleHint(QStyle::SH_Widget_Animate))
		new SettingsExit(panel);
}

// The editor owns the controls and their signal connections. Only the
// presentation changes when the user enters the detailed view.
void prepareEditor(ConfigWidget *editor, QWidget *panel, bool audio) {
	editor->setProperty("settingsEditor", true);
	editor->setAttribute(Qt::WA_StyledBackground);
	editor->setStyleSheet(QStringLiteral(
		"QWidget[settingsEditor=true] {background:palette(window);}"
		"QGroupBox {background:transparent; border:none; padding:30px 0 0; margin:0;"
		"color:palette(highlight); font-size:15px; font-weight:600;}"
		"QGroupBox::title {subcontrol-origin:margin; subcontrol-position:top left; margin:0; padding:0;"
		"background:transparent; color:palette(highlight);}"
		"QLabel, QCheckBox, QRadioButton {background:transparent; color:palette(window-text); font-size:14px;}"
		"QLabel:disabled, QRadioButton:disabled {color:palette(mid);}"
		"QRadioButton {min-height:30px; spacing:10px;}"
		"QComboBox, QLineEdit, QAbstractSpinBox {background:palette(base); color:palette(text);"
		"border:1px solid transparent; border-radius:8px; padding:6px 10px; min-height:20px; font-size:14px;}"
		"QComboBox:focus, QLineEdit:focus, QAbstractSpinBox:focus {border-color:palette(highlight);}"
		"QComboBox:disabled, QLineEdit:disabled, QAbstractSpinBox:disabled {color:palette(mid);}"
		"QComboBox QLineEdit, QAbstractSpinBox QLineEdit {background:transparent; padding:0; border:none;}"
		"QPushButton {border-radius:8px; padding:7px 10px; font-size:14px;}"
		"QTreeView, QListView {border:none; border-radius:9px; background:palette(base);}"
		"QTreeView::item {min-height:30px; padding:2px;}"
		"QHeaderView::section {padding:6px 4px; border:none; background:palette(button); color:palette(button-text);}"
		"QSlider:horizontal {margin:0; padding:0; min-height:24px; background:transparent;}"
		"QSlider::groove:horizontal {height:4px; border:none; border-radius:2px; background:palette(mid);}"
		"QSlider::sub-page:horizontal {background:palette(highlight); border-radius:2px;}"
		"QSlider::handle:horizontal {background:palette(highlight); border:none; width:16px; height:16px;"
		"border-radius:8px; margin:-6px 0;}"
		"QSlider::handle:horizontal:disabled, QSlider::sub-page:horizontal:disabled {background:palette(mid);}"));
	editor->layout()->setContentsMargins(22, 8, 22, 20);
	editor->layout()->setSpacing(22);
	for (auto *group : editor->findChildren< QGroupBox * >()) {
		if (auto *layout = group->layout()) {
			layout->setContentsMargins(0, 0, 0, 0);
			layout->setSpacing(6);
		}
	}
	if (auto *background = editor->findChild< QStackedWidget * >(QStringLiteral("swBackgroundColor"))) {
		for (int i = 0; i < background->count(); ++i) {
			auto *layout = background->widget(i)->layout();
			layout->setContentsMargins(0, 4, 0, 4);
			layout->setSpacing(8);
		}
		background->setStyleSheet(QStringLiteral("QPushButton {padding:7px 12px; min-height:20px;} "
												 "QFrame#qccolorPreview {min-height:28px; border-radius:6px;}"));
	}
	if (audio) {
		editor->layout()->setContentsMargins(0, 0, 0, 14);
		editor->layout()->setSpacing(0);
		for (auto *group : editor->findChildren< QGroupBox * >(QString(), Qt::FindDirectChildrenOnly)) {
			group->setStyleSheet(QStringLiteral(
				"QGroupBox {border-top:1px solid palette(mid); padding:42px 22px 12px;} QGroupBox::title {padding:18px "
				"22px 0; font-size:14px; color:palette(window-text);} QGroupBox QGroupBox {border:none; padding:32px 0 "
				"0;} QGroupBox QGroupBox::title {padding:8px 0 0;}"));
			group->layout()->setSpacing(6);
		}
		if (auto *stack = editor->findChild< QStackedWidget * >(QStringLiteral("qswTransmit"))) {
			auto fit = [stack] {
				stack->setVisible(stack->currentWidget() && stack->currentWidget()->layout());
				for (int i = 0; i < stack->count(); ++i)
					stack->widget(i)->setSizePolicy(QSizePolicy::Preferred, i == stack->currentIndex()
																				? QSizePolicy::Preferred
																				: QSizePolicy::Ignored);
			};
			QObject::connect(stack, &QStackedWidget::currentChanged, stack, fit);
			fit();
		}
		if (auto *meter = editor->findChild< QWidget * >(QStringLiteral("abSpeech")))
			meter->setProperty("segmented", true);
	}
	for (auto *label : editor->findChildren< QLabel * >()) {
		auto *combo = qobject_cast< QComboBox * >(label->buddy());
		if (!combo || combo->isEditable())
			continue;
		auto *grid = qobject_cast< QGridLayout * >(label->parentWidget()->layout());
		if (!grid || grid->indexOf(combo) < 0 || grid->indexOf(label) < 0)
			continue;
		int r, c, rs, cs;
		grid->getItemPosition(grid->indexOf(label), &r, &c, &rs, &cs);
		auto *choice = new SettingsChoice::Row(panel, combo, label->text());
		grid->removeWidget(combo);
		combo->hide();
		label->hide();
		grid->addWidget(choice, r, 0, 1, -1);
		label->setBuddy(choice);
		combo->setFocusProxy(choice);
	}
	// The idle action and overlay mode are inline fields without a buddy label.
	for (auto *combo : editor->findChildren< QComboBox * >()) {
		if (combo->isEditable() || combo->focusProxy() || combo->isHidden())
			continue;
		auto *parentLayout = combo->parentWidget()->layout();
		if (!parentLayout)
			continue;
		auto *choice = new SettingsChoice::Row(panel, combo, QString());
		auto *item   = parentLayout->replaceWidget(combo, choice);
		if (!item) {
			delete choice;
			continue;
		}
		delete item;
		choice->setAccessibleName(combo->accessibleName().isEmpty() ? editor->title() : combo->accessibleName());
		combo->hide();
		combo->setFocusProxy(choice);
	}
	for (auto *label : editor->findChildren< QLabel * >()) {
		if (!label->text().isEmpty())
			label->setWordWrap(true);
	}
	for (auto *spin : editor->findChildren< QAbstractSpinBox * >()) {
		spin->setMinimumWidth(78);
	}
	for (auto *tree : editor->findChildren< QTreeWidget * >()) {
		tree->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		auto fitRows = [tree] {
			int height = tree->header()->isHidden() ? 0 : tree->header()->sizeHint().height();
			for (auto index = tree->model()->index(0, 0); index.isValid(); index = tree->indexBelow(index))
				height += tree->sizeHintForIndex(index).height();
			tree->setFixedHeight(qMax(120, height + tree->horizontalScrollBar()->sizeHint().height() + 8));
		};
		QObject::connect(tree->model(), &QAbstractItemModel::rowsInserted, tree, fitRows, Qt::QueuedConnection);
		QObject::connect(tree->model(), &QAbstractItemModel::rowsRemoved, tree, fitRows, Qt::QueuedConnection);
		QObject::connect(tree->model(), &QAbstractItemModel::modelReset, tree, fitRows, Qt::QueuedConnection);
		QObject::connect(tree, &QTreeView::expanded, tree, fitRows);
		QObject::connect(tree, &QTreeView::collapsed, tree, fitRows);
		QTimer::singleShot(0, tree, fitRows);
	}
	for (auto *tabs : editor->findChildren< QTabWidget * >())
		new WidgetMotion::TabIndicator(tabs->tabBar());
}

// Compare the values of the original editors, never their quick-page mirrors.
// Calling save() to detect edits would also run plugin and audio side effects.
QVariantList editorValues(ConfigWidget *editor) {
	QVariantList values;
	for (auto *button : editor->findChildren< QAbstractButton * >())
		if (button->isCheckable() && !button->objectName().isEmpty() && !button->inherits("QToolButton"))
			values << button->isChecked();
	for (auto *combo : editor->findChildren< QComboBox * >()) {
		if (combo->objectName().isEmpty())
			continue;
		// The language picker lazily expands its model on first use.
		if (combo->objectName() == QStringLiteral("qcbLanguage"))
			values << combo->currentData().toString();
		else
			values << combo->currentIndex() << combo->currentData();
	}
	for (auto *slider : editor->findChildren< QSlider * >())
		values << slider->value();
	for (auto *spin : editor->findChildren< QAbstractSpinBox * >())
		values << spin->property("value");
	for (auto *line : editor->findChildren< QLineEdit * >())
		if (!line->objectName().isEmpty() && line->objectName() != QStringLiteral("themeSearch")
			&& !qobject_cast< QAbstractSpinBox * >(line->parentWidget()))
			values << line->text();
	for (auto *tree : editor->findChildren< QTreeWidget * >()) {
		for (int i = 0; i < tree->topLevelItemCount(); ++i) {
			const auto *item = tree->topLevelItem(i);
			for (int col = 0; col < tree->columnCount(); ++col)
				values << item->data(col, Qt::DisplayRole) << item->data(col, Qt::CheckStateRole);
		}
	}
	for (auto *list : editor->findChildren< QListWidget * >()) {
		if (list->objectName() == QStringLiteral("lightGallery")
			|| list->objectName() == QStringLiteral("darkGallery")) {
			values << (list->currentItem() ? list->currentItem()->text() : QString());
		} else {
			for (int i = 0; i < list->count(); ++i)
				values << list->item(i)->data(Qt::UserRole) << list->item(i)->checkState();
		}
	}
	if (auto *tabs = editor->findChild< QTabWidget * >(QStringLiteral("themePages"))) {
		if (!editor->findChild< QCheckBox * >(QStringLiteral("followSystem"))->isChecked())
			values << tabs->currentIndex();
		auto *color = editor->findChild< QStackedWidget * >(QStringLiteral("swBackgroundColor"));
		values << (color->currentIndex() == 0
					   ? color->findChild< QFrame * >(QStringLiteral("qccolorPreview"))->styleSheet()
					   : QString());
	}
	return values;
}

class SettingsLink final : public QPushButton {
public:
	std::function< QString() > summary;
	explicit SettingsLink(const QString &title) : QPushButton(title) {
		setAutoDefault(false);
		setMinimumHeight(46);
		setCursor(Qt::PointingHandCursor);
		setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
		new WidgetMotion::ControlFeedback(this);
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter p(this);
		p.setRenderHint(QPainter::Antialiasing);
		auto f = font();
		f.setPixelSize(15);
		p.setFont(f);
		if (!isEnabled())
			p.setOpacity(.5);
		p.setPen(palette().windowText().color());
		if (isCheckable()) {
			const QString value = summary ? summary() : QString();
			const int limit     = width() - 68;
			const int used      = qMin(limit, p.fontMetrics().horizontalAdvance(text()) + 14);
			p.drawText(rect().adjusted(22, 0, -42, 0), Qt::AlignVCenter,
					   p.fontMetrics().elidedText(text(), Qt::ElideRight, limit));
			p.setOpacity(.68);
			p.drawText(rect().adjusted(22 + used, 0, -42, 0), Qt::AlignVCenter | Qt::AlignRight,
					   p.fontMetrics().elidedText(value, Qt::ElideRight, limit - used));
			const int x = width() - 28, y = height() / 2, dy = isChecked() ? -2 : 2;
			p.setPen(QPen(palette().windowText().color(), 1.5));
			p.drawPolyline(QPolygon({ QPoint(x - 5, y - dy), QPoint(x, y + dy), QPoint(x + 5, y - dy) }));
			if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange))
				p.drawLine(22, height() - 1, width() - 22, height() - 1);
			return;
		}
		p.drawText(rect().adjusted(2, 0, -24, 0), Qt::AlignVCenter,
				   p.fontMetrics().elidedText(text(), Qt::ElideRight, width() - 26));
		const int x = width() - 10, y = height() / 2;
		p.setOpacity(.7);
		p.setPen(QPen(palette().windowText().color(), 1.5));
		p.drawPolyline(QPolygon({ QPoint(x - 4, y - 5), QPoint(x + 1, y), QPoint(x - 4, y + 5) }));
		if (hasFocus() && testAttribute(Qt::WA_KeyboardFocusChange))
			p.drawLine(0, height() - 1, width(), height() - 1);
	}
};

void prepareAudioInput(ConfigWidget *editor) {
	auto *outer = qobject_cast< QVBoxLayout * >(editor->layout());
	if (!outer)
		return;
	outer->setAlignment(Qt::AlignTop);
	// The Designer form reserves 151px beneath the last group.
	if (outer->count() && outer->itemAt(outer->count() - 1)->spacerItem())
		delete outer->takeAt(outer->count() - 1);
	auto label = [editor](const QString &name) { return editor->findChild< QLabel * >(name); };
	for (auto name : { QStringLiteral("qlTransmitHold"), QStringLiteral("qlQuality"), QStringLiteral("qlFrames"),
					   QStringLiteral("qlAmp") })
		label(name)->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
	auto *misc = editor->findChild< QGroupBox * >(QStringLiteral("qgbMisc"));
	auto *grid = qobject_cast< QGridLayout * >(misc->layout());
	grid->setColumnStretch(0, 1);
	for (auto *button : misc->findChildren< QPushButton * >()) {
		if (!button->objectName().startsWith(QStringLiteral("qpb")))
			continue;
		const auto path = button->objectName().contains(QStringLiteral("Browse"))  ? "M3 19V5h7l2 3h9v11z"
						  : button->objectName().endsWith(QStringLiteral("Reset")) ? "M4 4v6h6M4 10a8 8 0 1 1 1 7"
																				   : "M7 4v16l13-8z";
		const auto name = button->text().remove(QLatin1Char('&'));
		const auto key  = button->shortcut();
		button->setAccessibleName(name);
		button->setToolTip(name);
		button->setText(QString());
		button->setShortcut(key);
		button->setIcon(outlineIcon(path, editor->palette().windowText().color()));
		button->setFixedSize(36, 34);
	}
	for (auto name : { QStringLiteral("qlPushClickOn"), QStringLiteral("qlPushClickOff") })
		label(name)->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
	auto *idle = misc->findChild< QComboBox * >(QStringLiteral("qcbIdleAction"));
	if (auto *row = qobject_cast< QPushButton * >(idle->focusProxy())) {
		auto *title = label(QStringLiteral("qliIdle"));
		row->setText(title->text());
		row->setAccessibleName(row->text());
		title->hide();
		label(QStringLiteral("qlIdle2"))->hide();
		grid->removeWidget(row);
		grid->addWidget(row, 8, 0, 1, 3);
		auto *time    = misc->findChild< QSpinBox * >(QStringLiteral("qsbIdle"));
		auto *minutes = label(QStringLiteral("qlIdle"));
		minutes->setText(ConfigDialog::tr("Minutes of inactivity"));
		auto *line = misc->findChild< QHBoxLayout * >(QStringLiteral("horizontalLayout"));
		line->removeWidget(minutes);
		line->insertWidget(0, minutes, 1);
		auto *undo = misc->findChild< QCheckBox * >(QStringLiteral("qcbUndoIdleAction"));
		auto sync  = [=] {
            for (QWidget *item : QList< QWidget * >{ time, minutes, undo })
                item->setVisible(time->isEnabled());
		};
		QObject::connect(idle, &QComboBox::currentIndexChanged, misc, sync);
		sync();
	}
	auto *ptt      = misc->findChild< QCheckBox * >(QStringLiteral("qcbEnableCuePTT"));
	auto *vad      = misc->findChild< QCheckBox * >(QStringLiteral("qcbEnableCueVAD"));
	auto *mute     = misc->findChild< QCheckBox * >(QStringLiteral("qcbMuteCue"));
	auto showPaths = [=] {
		for (int i = 0; i < grid->count(); ++i) {
			int row, column, rows, columns;
			grid->getItemPosition(i, &row, &column, &rows, &columns);
			if (auto *widget = grid->itemAt(i)->widget()) {
				if (row >= 2 && row <= 5)
					widget->setVisible(ptt->isChecked() || vad->isChecked());
				else if (row == 7)
					widget->setVisible(mute->isChecked());
			}
		}
	};
	for (auto *cue : { ptt, vad, mute })
		QObject::connect(cue, &QCheckBox::toggled, misc, showPaths);
	showPaths();
	label(QStringLiteral("qlAudioCue"))->hide();
	misc->setTitle(ConfigDialog::tr("Sounds and inactivity"));
	for (auto name : { QStringLiteral("qgbCompression"), QStringLiteral("qgbAudio"), QStringLiteral("qgbMisc") }) {
		auto *group  = editor->findChild< QGroupBox * >(name);
		auto *toggle = new SettingsLink(group->title());
		toggle->setCheckable(true);
		if (name == QStringLiteral("qgbCompression"))
			toggle->summary = [value = label(QStringLiteral("qlQuality"))] { return value->text(); };
		else if (name == QStringLiteral("qgbAudio"))
			toggle->summary = [group] {
				for (auto *option : group->findChildren< QRadioButton * >())
					if (option->isChecked())
						return option->text().remove(QLatin1Char('&'));
				return QString();
			};
		group->setProperty("sectionToggle", QVariant::fromValue< QObject * >(toggle));
		group->setTitle(QString());
		group->setStyleSheet(group->styleSheet()
							 + QStringLiteral("QGroupBox#%1 {border:none; padding:0 22px 14px;}").arg(name));
		outer->insertWidget(outer->indexOf(group), toggle);
		group->hide();
		auto *motion = new QPropertyAnimation(group, "maximumHeight", group);
		motion->setDuration(160);
		motion->setEasingCurve(QEasingCurve::OutCubic);
		auto finish = [=] {
			group->setVisible(toggle->isChecked());
			group->setMaximumHeight(QWIDGETSIZE_MAX);
			toggle->update();
		};
		QObject::connect(motion, &QPropertyAnimation::finished, group, finish);
		QObject::connect(toggle, &QPushButton::toggled, group, [=](bool expand) {
			motion->stop();
			if (!toggle->style()->styleHint(QStyle::SH_Widget_Animate) || toggle->property("searchReveal").toBool()) {
				finish();
				return;
			}
			motion->setStartValue(group->isHidden() ? 0 : group->height());
			motion->setEndValue(expand ? qMax(group->heightForWidth(editor->width()), group->sizeHint().height()) : 0);
			group->show();
			motion->start();
		});
	}
}

// Keep the event model and its save/reset logic. Only the selected event's
// actions are presented, so a translated table never needs to scroll sideways.
void prepareNotifications(LogConfig *editor, QWidget *panel) {
	auto *tree    = editor->qtwMessages;
	auto *outer   = qobject_cast< QVBoxLayout * >(editor->layout());
	auto *actions = new QWidget(editor);
	auto *layout  = new QVBoxLayout(actions);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	outer->insertWidget(0, actions);
	tree->hide();
	editor->setStyleSheet(editor->styleSheet()
						  + QStringLiteral("QGroupBox::title {color:palette(window-text); font-size:14px;}"
										   "QGroupBox {padding-top:24px;}"));
	for (auto *group : editor->findChildren< QGroupBox * >())
		group->layout()->setSpacing(0);
	for (auto *spin : editor->findChildren< QSpinBox * >())
		spin->setMaximumWidth(qMax(96, spin->sizeHint().width()));
	if (!editor->qgbTTS->isEnabled()) {
		editor->qgbTTS->hide();
		editor->qsbTTSVolume->hide();
	}

	editor->qlNotificationVolume->setText(ConfigDialog::tr("Notification volume"));
	editor->qlCueVolume->setText(ConfigDialog::tr("Sound volume"));
	editor->qgbMessageVolumeGrid->setColumnStretch(0, 1);
	editor->qgbMessageVolumeGrid->setVerticalSpacing(6);
	auto *chat = qobject_cast< QGridLayout * >(editor->qgbMaxBlocks->layout());
	chat->removeItem(editor->horizontalSpacer);
	delete editor->horizontalSpacer;
	editor->horizontalSpacer = nullptr;
	chat->setColumnStretch(0, 1);
	chat->setHorizontalSpacing(12);
	chat->setVerticalSpacing(6);
	chat->setAlignment(editor->qsbChatMessageMargins, Qt::AlignRight);
	editor->label_2->setText(LogConfig::tr("User limit for notifications"));
	editor->label->hide();
	editor->horizontalLayout->setStretch(0, 1);
	editor->horizontalLayout->setSpacing(12);
	editor->qgbMisc->layout()->setSpacing(6);

	auto *events = new QComboBox(actions);
	events->hide();
	for (int i = 0; i < tree->topLevelItemCount(); ++i)
		events->addItem(tree->topLevelItem(i)->text(LogConfig::ColMessage));
	auto *choice = new SettingsChoice::Row(panel, events, ConfigDialog::tr("Event"));
	layout->addWidget(choice);
	tree->setFocusProxy(choice);
	auto current                      = [=] { return tree->topLevelItem(events->currentIndex()); };
	const QMap< int, QString > labels = { { LogConfig::ColConsole, ConfigDialog::tr("Show in chat") },
										  { LogConfig::ColNotification, ConfigDialog::tr("Desktop notification") },
										  { LogConfig::ColHighlight, ConfigDialog::tr("Highlight window") },
										  { LogConfig::ColTTS, ConfigDialog::tr("Text to speech") },
										  { LogConfig::ColMessageLimit, ConfigDialog::tr("Respect user limit") },
										  { LogConfig::ColStaticSound, ConfigDialog::tr("Play a sound") } };
	QMap< int, SettingsSwitch * > switches;
	for (auto it = labels.cbegin(); it != labels.cend(); ++it) {
		const int column = it.key();
		if (tree->isColumnHidden(column))
			continue;
		auto *toggle = new SettingsSwitch(it.value());
		layout->addWidget(toggle);
		switches.insert(column, toggle);
		QObject::connect(toggle, &QCheckBox::clicked, actions, [=](bool enabled) {
			auto *item = current();
			tree->setCurrentItem(item);
			item->setSelected(true);
			item->setCheckState(column, enabled ? Qt::Checked : Qt::Unchecked);
			tree->clearSelection();
		});
	}

	auto *sound   = new QWidget(actions);
	auto *buttons = new QHBoxLayout(sound);
	buttons->setContentsMargins(0, 0, 0, 0);
	auto *file = new QPushButton(sound);
	file->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
	file->setIcon(outlineIcon("M3 19V5h7l2 3h9v11z", editor->palette().windowText().color()));
	buttons->addWidget(file, 1);
	auto *play = new QPushButton(sound);
	play->setIcon(outlineIcon("M7 4v16l13-8z", editor->palette().windowText().color()));
	play->setToolTip(ConfigDialog::tr("Preview sound"));
	play->setAccessibleName(play->toolTip());
	buttons->addWidget(play);
	layout->addWidget(sound);
	for (auto *button : { file, play }) {
		button->setAutoDefault(false);
		button->setCursor(Qt::PointingHandCursor);
		new WidgetMotion::ControlFeedback(button);
		QObject::connect(button, &QPushButton::clicked, actions, [=] {
			auto *item = current();
			tree->setCurrentItem(item);
			item->setSelected(true);
			if (button == file)
				editor->browseForAudioFile();
			else
				editor->on_qtwMessages_itemClicked(item, LogConfig::ColStaticSoundPath);
			tree->clearSelection();
		});
	}
	auto refresh = [=] {
		auto *item      = current();
		const bool bulk = events->currentIndex() == 0;
		for (auto it = switches.cbegin(); it != switches.cend(); ++it) {
			const int column = it.key();
			auto *toggle     = it.value();
			QString text     = labels.value(column);
			if (bulk) {
				int count = 0;
				for (int i = 1; i < tree->topLevelItemCount(); ++i)
					if (tree->topLevelItem(i)->checkState(column) == Qt::Checked)
						++count;
				if (count && count < tree->topLevelItemCount() - 1)
					text += QStringLiteral("  (%1/%2)").arg(count).arg(tree->topLevelItemCount() - 1);
			}
			toggle->setText(text);
			toggle->setChecked(item->checkState(column) == Qt::Checked);
			toggle->setToolTip(item->toolTip(column));
			toggle->setWhatsThis(item->whatsThis(column));
		}
		sound->setVisible(!bulk);
		const auto path = item->text(LogConfig::ColStaticSoundPath);
		const auto name = path.isEmpty() ? ConfigDialog::tr("Choose sound") : QFileInfo(path).fileName();
		file->setText(
			file->fontMetrics().elidedText(name, Qt::ElideMiddle, 200).replace(QLatin1Char('&'), QStringLiteral("&&")));
		file->setToolTip(path);
		play->setEnabled(!path.isEmpty());
	};
	QObject::connect(events, &QComboBox::currentIndexChanged, actions, refresh);
	QObject::connect(tree, &QTreeWidget::itemChanged, actions, refresh);
	refresh();
}

// Let the surrounding settings page own scrolling, even over a tile.
class InlineThemeGallery final : public ThemeGallery {
public:
	bool expanded = false;
	QString query;
	void fitRows() {
		if (gridSize().width() <= 0)
			return;
		const int columns = qMax(1, viewport()->width() / gridSize().width());
		int shown         = 0;
		const int first   = currentRow() >= columns ? columns - 1 : columns;
		for (int i = 0; i < count(); ++i) {
			const bool visible = query.isEmpty() ? (expanded || i < first || i == currentRow())
												 : item(i)->text().contains(query, Qt::CaseInsensitive);
			if (item(i)->isHidden() == visible)
				item(i)->setHidden(!visible);
			if (visible)
				++shown;
		}
		setFixedHeight(shown ? ((shown + columns - 1) / columns) * gridSize().height() + 4 : 48);
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		ThemeGallery::resizeEvent(event);
		fitRows();
	}
	void wheelEvent(QWheelEvent *event) override { event->ignore(); }
};

class ThemeTileDelegate final : public QStyledItemDelegate {
public:
	explicit ThemeTileDelegate(ThemeGallery *view) : QStyledItemDelegate(view), gallery(view) {}
	QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return gallery->gridSize(); }
	void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		const bool selected = opt.state.testFlag(QStyle::State_Selected);
		const QRect tile    = opt.rect.adjusted(6, 4, -6, -4);
		const QSize size    = gallery->iconSize().boundedTo(tile.size());
		const QRect image(QPoint(tile.center().x() - size.width() / 2, tile.top()), size);
		QPainterPath clip;
		clip.addRoundedRect(image, 6, 6);
		p->setClipPath(clip);
		qvariant_cast< QIcon >(index.data(Qt::DecorationRole)).paint(p, image);
		p->setClipping(false);
		const QColor accent = opt.palette.highlight().color();
		if (selected) {
			p->setPen(QPen(accent, 2));
			p->setBrush(Qt::NoBrush);
			p->drawRoundedRect(image.adjusted(-2, -2, 2, 2), 8, 8);
		}
		auto font = opt.font;
		font.setPixelSize(13);
		p->setFont(font);
		p->setPen(selected ? accent : opt.palette.windowText().color());
		p->drawText(QRect(image.left(), image.bottom() + 5, image.width(), 22), Qt::AlignVCenter,
					p->fontMetrics().elidedText(index.data().toString(), Qt::ElideRight, image.width()));
		p->restore();
	}

private:
	ThemeGallery *gallery;
};

enum SearchRole { EditorRole = Qt::UserRole + 2, ControlRole };

QStringList searchWords(const QString &text) {
	static const QRegularExpression separator(QStringLiteral("[^\\p{L}\\p{N}]+"));
	return text.toCaseFolded().split(separator, Qt::SkipEmptyParts);
}

// Index the translated form strings once per dialog. Opening hidden editors
// to discover labels would enumerate devices and initialize plugins on search.
void indexForm(QListWidget *list, int key, const QString &form, const QString &section, int category) {
	QFile file(QStringLiteral(":/settings-forms/%1.ui").arg(form));
	if (!file.open(QIODevice::ReadOnly))
		return;
	QDomDocument doc;
#if QT_VERSION >= QT_VERSION_CHECK(6, 5, 0)
	if (!doc.setContent(&file, QDomDocument::ParseOption::Default))
#else
	if (!doc.setContent(&file, false))
#endif
		return;
	const auto context = doc.documentElement().firstChildElement(QStringLiteral("class")).text().toUtf8();
	const auto widgets = doc.elementsByTagName(QStringLiteral("widget"));
	for (int i = 0; i < widgets.count(); ++i) {
		auto widget   = widgets.at(i).toElement();
		const auto id = widget.attribute(QStringLiteral("name"));
#ifndef Q_OS_WIN
		if (key == Keys && id != QLatin1String("qcbEnableGlobalShortcuts") && id != QLatin1String("qgbShortcuts"))
			continue;
#endif
#ifndef USE_RNNOISE
		if (id == QLatin1String("qrbNoiseSupRNNoise") || id == QLatin1String("qrbNoiseSupBoth"))
			continue;
#endif
#ifdef USE_NO_TTS
		if (id == QLatin1String("qlTTSVolume")
			|| (key == Messages
				&& (id == QLatin1String("qgbTTS") || id == QLatin1String("qcbEnableTTS")
					|| id == QLatin1String("qcbNoScope") || id == QLatin1String("qcbNoAuthor")
					|| id == QLatin1String("qcbReadBackOwn") || id == QLatin1String("qlThreshold"))))
			continue;
#endif
		if (id == QLatin1String("noThemes") || id == QLatin1String("qlIdle") || id == QLatin1String("qlIdle2")
			|| (key == Messages && id == QLatin1String("label")))
			continue;
		const auto type = widget.attribute(QStringLiteral("class"));
		if (type != QLatin1String("SettingsSwitch") && type != QLatin1String("QLabel")
			&& type != QLatin1String("QGroupBox") && type != QLatin1String("QRadioButton")
			&& type != QLatin1String("QPushButton"))
			continue;
		for (auto prop = widget.firstChildElement(QStringLiteral("property")); !prop.isNull();
			 prop      = prop.nextSiblingElement(QStringLiteral("property"))) {
			const auto name = prop.attribute(QStringLiteral("name"));
			if (name != QLatin1String("title") && name != QLatin1String("text"))
				continue;
			const auto label  = prop.firstChildElement(QStringLiteral("string"));
			const auto source = label.text().trimmed();
			if (source.size() < 3 || source == QLatin1String("TextLabel") || source == QLatin1String("vol")
				|| source.size() > 90 || source.startsWith(QLatin1Char('<'))
				|| label.attribute(QStringLiteral("notr")) == QLatin1String("true") || searchWords(source).isEmpty())
				continue;
			auto text = QCoreApplication::translate(context.constData(), source.toUtf8().constData());
			text.remove(QLatin1Char('&'));
			auto *result = new QListWidgetItem(list->item(category)->icon(), text, list);
			result->setData(Qt::UserRole, QStringList{ section, text, source }.join(QLatin1Char(' ')));
			result->setData(Qt::UserRole + 1, section);
			result->setData(EditorRole, key);
			result->setData(ControlRole, id);
			result->setHidden(true);
		}
	}
}

class CategoryDelegate final : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;
	QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &index) const override {
		if (index.data(EditorRole).isValid())
			return QSize(200, 56);
		return QSize(200, index.row() == Profile ? 84 : 46 + gap(index.row()));
	}
	void paint(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override {
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		const int row = index.row();
		QRect r       = opt.rect;
		if (gap(row)) {
			p->fillRect(QRect(r.left(), r.top() + 7, r.width(), 7), opt.palette.window().color().lightness() > 128
																		? QColor(0, 0, 0, 25)
																		: QColor(255, 255, 255, 20));
			r.adjust(0, 21, 0, 0);
		}
		const auto *list = qobject_cast< const QListWidget * >(opt.widget);
		if ((list && list->property("searchActive").toBool() && list->currentIndex() == index)
			|| ((opt.state & QStyle::State_HasFocus) && (opt.state & QStyle::State_KeyboardFocusChange))) {
			auto hover = opt.palette.highlight().color();
			hover.setAlpha(38);
			p->setPen(Qt::NoPen);
			p->setBrush(hover);
			p->drawRoundedRect(r.adjusted(8, 1, -8, -1), 8, 8);
		}
		const int x = r.width() < 420 ? 17 : 24;
		const int y = r.center().y();
		auto font   = opt.font;
		font.setPixelSize(15);
		p->setFont(font);
		p->setPen(opt.palette.windowText().color());
		const QString title = index.data().toString();
		if (index.data(EditorRole).isValid()) {
			qvariant_cast< QIcon >(index.data(Qt::DecorationRole)).paint(p, QRect(x, y - 10, 21, 21));
			const int width = r.width() - 2 * x - 58;
			p->drawText(QRect(x + 35, y - 21, width, 23), Qt::AlignVCenter,
						p->fontMetrics().elidedText(title, Qt::ElideRight, width));
			font.setPixelSize(12);
			p->setFont(font);
			p->setOpacity(.72);
			p->drawText(QRect(x + 35, y + 2, width, 19), Qt::AlignVCenter,
						p->fontMetrics().elidedText(index.data(Qt::UserRole + 1).toString(), Qt::ElideRight, width));
		} else if (row == Profile) {
			QRect avatar(x, y - 31, 62, 62);
			qvariant_cast< QIcon >(index.data(Qt::DecorationRole)).paint(p, avatar);
			font.setBold(true);
			font.setPixelSize(17);
			p->setFont(font);
			p->setPen(opt.palette.windowText().color());
			p->drawText(QRect(x + 76, y - 22, r.width() - 2 * x - 100, 23), Qt::AlignVCenter,
						p->fontMetrics().elidedText(title, Qt::ElideRight, r.width() - 2 * x - 100));
			font.setBold(false);
			font.setPixelSize(13);
			p->setFont(font);
			p->drawText(QRect(x + 76, y + 3, 200, 21), Qt::AlignVCenter, index.data(Qt::UserRole + 1).toString());
		} else {
			qvariant_cast< QIcon >(index.data(Qt::DecorationRole)).paint(p, QRect(x, y - 10, 21, 21));
			const int width = r.width() - 2 * x - 58;
			p->drawText(QRect(x + 35, y - 16, width, 32), Qt::AlignVCenter,
						p->fontMetrics().elidedText(title, Qt::ElideRight, width));
			const int left      = x + 49 + p->fontMetrics().horizontalAdvance(title);
			const int available = r.width() - x - 26 - left;
			if (available > 30) {
				font.setPixelSize(13);
				p->setFont(font);
				p->setOpacity(0.78);
				p->drawText(
					QRect(left, y - 16, available, 32), Qt::AlignRight | Qt::AlignVCenter,
					p->fontMetrics().elidedText(index.data(Qt::UserRole + 1).toString(), Qt::ElideRight, available));
			}
		}
		p->setPen(QPen(opt.palette.windowText().color(), 1.5));
		const int right = r.right() - x - 6;
		p->drawPolyline(QPolygon({ QPoint(right - 4, y - 5), QPoint(right + 1, y), QPoint(right - 4, y + 5) }));
		p->restore();
	}

private:
	static int gap(int row) { return row == Voice || row == Appearance || row == NetworkCategory ? 21 : 0; }
};
} // namespace

// init static member fields
QMutex ConfigDialog::s_existingWidgetsMutex;
QHash< QString, ConfigWidget * > ConfigDialog::s_existingWidgets;

ConfigDialog::ConfigDialog(QWidget *p) : QDialog(p) {
	// Establish the final parent and style before creating the settings pages.
	m_shade = p;
	setParent(p, Qt::Widget);
	setupUi(this);
	setAutoFillBackground(false);
	setAttribute(Qt::WA_StyledBackground);
	setStyleSheet(QStringLiteral("QDialog#ConfigDialog { background:transparent; border:none; }"
								 "QStackedWidget#qswPages, QDialogButtonBox { background:transparent; border:none; }"));
	gridLayout->setSizeConstraint(QLayout::SetNoConstraint);


	{
		QMutexLocker lock(&s_existingWidgetsMutex);
		s_existingWidgets.clear();
	}


	s = Global::get().s;

	QPushButton *okButton = dialogButtonBox->button(QDialogButtonBox::Ok);
	okButton->setToolTip(tr("Accept changes"));
	okButton->setWhatsThis(tr("This button will accept current settings and return to the application.<br />"
							  "The settings will be stored to disk when you leave the application."));

	QPushButton *cancelButton = dialogButtonBox->button(QDialogButtonBox::Cancel);
	cancelButton->setToolTip(tr("Reject changes"));
	cancelButton->setWhatsThis(tr("This button will reject all changes and return to the application.<br />"
								  "The settings will be reset to the previous positions."));

	QPushButton *applyButton = dialogButtonBox->button(QDialogButtonBox::Apply);
	applyButton->setToolTip(tr("Apply changes"));
	applyButton->setWhatsThis(tr("This button will immediately apply all changes."));

	QPushButton *resetButton = pageButtonBox->addButton(QDialogButtonBox::Reset);
	resetButton->setToolTip(tr("Undo changes for current page"));
	resetButton->setWhatsThis(
		tr("This button will revert any changes done on the current page to the most recent applied settings."));

	QPushButton *restoreButton = pageButtonBox->addButton(QDialogButtonBox::RestoreDefaults);
	restoreButton->setToolTip(tr("Restore defaults for current page"));
	restoreButton->setWhatsThis(
		tr("This button will restore the defaults for the settings on the current page. Other pages will not be "
		   "changed.<br />"
		   "To restore all settings to their defaults, you can press the \"Defaults (All)\" button."));

	QPushButton *restoreAllButton = pageButtonBox->addButton(tr("Defaults (All)"), QDialogButtonBox::ResetRole);
	restoreAllButton->setToolTip(tr("Restore all defaults"));
	restoreAllButton->setWhatsThis(tr("This button will restore the defaults for all settings."));
	// Keep the original reset handlers, including the confirmation for all pages.
	pageButtonBox->hide();
	resetMenu->setAccessibleName(resetMenu->text());
	resetMenu->setToolTip(resetMenu->text());
	resetMenu->setText(QStringLiteral("•••"));
	resetMenu->setFixedSize(36, 36);
	resetMenu->setStyleSheet(QStringLiteral("QToolButton {background:transparent; border:none; padding:0;} "
											"QToolButton::menu-indicator {image:none;width:0;}"));
	auto *menu = new QMenu(resetMenu);
	resetMenu->setMenu(menu);
	menu->addAction(tr("Undo changes on this page"), resetButton, &QPushButton::click);
	menu->addAction(tr("Restore defaults on this page"), restoreButton, &QPushButton::click);
	menu->addSeparator();
	menu->addAction(tr("Restore all defaults…"), restoreAllButton, &QPushButton::click);

	gridLayout->setContentsMargins(0, 0, 0, 0);
	gridLayout->setSpacing(0);
	gridLayout->setRowStretch(1, 1);
	heading->setContentsMargins(16, 12, 16, 12);
	heading->setSpacing(12);

	searchSettings->setMinimumWidth(0);
	// Keep navigation stationary while the results below the search field resize.
	heading->removeWidget(searchSettings);
	gridLayout->removeItem(heading);
	auto *header = new QVBoxLayout;
	header->setSpacing(0);
	header->addLayout(heading);
	auto *searchRow = new QHBoxLayout;
	searchRow->setContentsMargins(11, 0, 11, 0);
	searchRow->addWidget(searchSettings);
	header->addLayout(searchRow);
	gridLayout->addLayout(header, 0, 0, 1, 2, Qt::AlignTop);
	searchSettings->setPlaceholderText(tr("Search"));
	auto *magnifier = searchSettings->addAction(QIcon(), QLineEdit::LeadingPosition);
	magnifier->setObjectName(QStringLiteral("searchMagnifier"));
	magnifier->setEnabled(false);
	searchSettings->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	heading->setStretch(1, 1);
	m_searchButton = new QToolButton(this);
	m_closeButton  = new QToolButton(this);
	heading->addWidget(m_searchButton);
	heading->addWidget(m_closeButton);
	m_searchButton->setAccessibleName(tr("Search settings"));
	m_closeButton->setAccessibleName(tr("Close"));
	for (auto *button : { backButton, m_searchButton, m_closeButton }) {
		button->setAutoRaise(true);
		button->setCursor(Qt::PointingHandCursor);
		button->setStyleSheet(
			QStringLiteral("QToolButton {border:1px solid transparent; background:transparent; padding:0; "
						   "border-radius:10px;} QToolButton[keyboardFocus=true] {border-color:palette(highlight);}"));
		button->installEventFilter(this);
		new WidgetMotion::ControlFeedback(button);
		button->setFixedSize(36, 36);
		button->setIconSize(QSize(21, 21));
	}
	qlwIcons->setItemDelegate(new CategoryDelegate(qlwIcons));
	qlwIcons->setUniformItemSizes(false);
	qlwIcons->setMouseTracking(true);
	new WidgetMotion::ControlFeedback(qlwIcons->viewport(), qlwIcons);
	new WidgetMotion::WheelScroll(qlwIcons);
	qlwIcons->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	qlwIcons->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	qlwIcons->setFrameShape(QFrame::NoFrame);
	qlwIcons->setSelectionMode(QAbstractItemView::NoSelection);
	qlwIcons->setCursor(Qt::PointingHandCursor);
	qlwIcons->setStyleSheet(
		QStringLiteral("QListWidget#qlwIcons {background:transparent;border:none;padding:0;margin:0;}"
					   "QScrollBar:vertical {width:5px;}"));
	dialogButtonBox->button(QDialogButtonBox::Ok)->setText(tr("Save changes"));
	dialogButtonBox->button(QDialogButtonBox::Cancel)->setText(tr("Discard"));
	setPanelColors(qApp->palette());
	horizontalLayout->setContentsMargins(16, 8, 16, 8);
	for (auto *button : dialogButtonBox->buttons())
		if (auto *push = qobject_cast< QPushButton * >(button)) {
			new WidgetMotion::ControlFeedback(push);
			push->setAutoDefault(false);
			push->setDefault(false);
		}
	connect(m_closeButton, &QToolButton::clicked, this, &ConfigDialog::reject);
	m_searchButton->setObjectName(QStringLiteral("settingsSearchButton"));
	searchSettings->setClearButtonEnabled(true);
	searchSettings->setStyleSheet(QStringLiteral("QLineEdit {border:none; background:transparent; padding:0 0 6px; "
												 "font-size:14px; min-height:44px; max-height:44px;}"));
	searchSettings->installEventFilter(this);
	connect(m_searchButton, &QToolButton::clicked, this, [this]() {
		m_searching = true;
		filterPages(searchSettings->text());
		searchSettings->setFocus();
	});
	const auto open = [this](QListWidgetItem *item) {
		if (m_category >= 0 || !item || item->isHidden())
			return;
		if (!item->data(EditorRole).isValid()) {
			openCategory(qlwIcons->row(item));
			return;
		}
		const auto key = item->data(EditorRole).toInt();
		m_category     = Advanced;
		openDetails(key);
		auto *editor = qmWidgets.value(key);
		if (!editor) {
			showHome();
			return;
		}
		auto *target = editor->findChild< QWidget * >(item->data(ControlRole).toString());
		auto *scroll = qobject_cast< QScrollArea * >(qhPages.value(editor));
		if (target && scroll) {
			for (auto *parent = target->parentWidget(); parent && parent != editor; parent = parent->parentWidget()) {
				if (auto *tabs = qobject_cast< QTabWidget * >(parent)) {
					const QSignalBlocker blocker(tabs);
					for (int i = 0; i < tabs->count(); ++i)
						if (tabs->widget(i)->isAncestorOf(target))
							tabs->setCurrentIndex(i);
				}
			}
			if (auto *label = qobject_cast< QLabel * >(target); label && label->buddy())
				target = label->buddy();
			if (target->focusProxy())
				target = target->focusProxy();
			for (auto *ancestor = target; ancestor && ancestor != scroll; ancestor = ancestor->parentWidget()) {
				if (auto *toggle =
						qobject_cast< QAbstractButton * >(ancestor->property("sectionToggle").value< QObject * >())) {
					toggle->setProperty("searchReveal", true);
					toggle->setChecked(true);
					toggle->setProperty("searchReveal", false);
				}
			}
			QTimer::singleShot(0, target, [target, scroll]() {
				if (!target->isVisible())
					return;
				if (target->focusPolicy() != Qt::NoFocus)
					target->setFocus(Qt::TabFocusReason);
				scroll->ensureWidgetVisible(target, 24, 75);
			});
		}
	};
	connect(qlwIcons, &QListWidget::itemClicked, this, open);
	connect(qlwIcons, &QListWidget::itemActivated, this, open);
	connect(searchSettings, &QLineEdit::textChanged, this, &ConfigDialog::filterPages);
	connect(searchSettings, &QLineEdit::returnPressed, this, [this, open]() { open(qlwIcons->currentItem()); });
	connect(backButton, &QToolButton::clicked, this, [this]() {
		if (m_confirm) {
			const int previous = m_confirm->property("previous").toInt();
			const auto title   = m_confirm->property("title").toString();
			delete m_confirm;
			m_confirm = nullptr;
			if (previous >= 0)
				qswPages->setCurrentIndex(previous);
			m_closeButton->show();
			pageTitle->setWordWrap(false);
			updateNavigation();
			pageTitle->setText(title);
			return;
		}
		if (m_details >= 0 && !(m_searching && qlwIcons->currentRow() > Advanced)) {
			openCategory(m_category);
			return;
		}
		if (m_category < 0) {
			m_searching = false;
			const QSignalBlocker blocker(searchSettings);
			searchSettings->clear();
			filterPages(QString());
		}
		const bool returning = m_category >= 0;
		if (returning)
			beginTransition(qswPages);
		showHome();
		if (returning)
			animatePage(qlwIcons, -1);
	});
	showHome();
}

void ConfigDialog::beginTransition(QWidget *from) {
	delete m_snapshot.data();
	if (from->isVisible() && style()->styleHint(QStyle::SH_Widget_Animate))
		m_snapshot = new PageTransition(from, this);
}

void ConfigDialog::animatePage(QWidget *page, int direction) {
	if (!m_snapshot)
		return;
	gridLayout->activate();
	static_cast< PageTransition * >(m_snapshot.data())->start(page, direction);
}

void ConfigDialog::positionPanel() {
	m_shade->setGeometry(m_shade->parentWidget()->rect());
	const QSize available = m_shade->size();
	const int inset = available.width() <= 540 || available.height() < 540 ? 0 : qMin(32, available.height() / 25);
	const int limit = available.height() - 2 * inset;
	QSize size(available.width() <= 540 ? available.width() : 454, qMin(636, limit));
	if (m_confirm) {
		size.setWidth(qMin(454, available.width()));
		const int message = m_confirm->heightForWidth(size.width());
		size.setHeight(
			qMin(limit, heading->sizeHint().height() + message + horizontalLayout->sizeHint().height() + 12));
	} else if (m_category >= 0) {
		if (m_details == Keys || m_details == Extensions || m_details == 6000)
			size.setWidth(qMin(720, available.width()));
		auto *scroll = qobject_cast< QScrollArea * >(qswPages->currentWidget());
		if (scroll && scroll->widget()) {
			auto *content       = scroll->widget();
			const int bodyWidth = size.width() - scroll->verticalScrollBar()->sizeHint().width();
			const int body =
				content->hasHeightForWidth() ? content->heightForWidth(bodyWidth) : content->sizeHint().height();
			const int footer = m_dirty ? horizontalLayout->sizeHint().height() : 0;
			const int needed = heading->sizeHint().height() + qMax(body, content->minimumSizeHint().height()) + footer
							   - content->contentsMargins().bottom();
			const bool overflow = !m_dirty && needed > limit;
			content->setContentsMargins(0, 0, 0, overflow ? inset : 0);
			size.setHeight(overflow ? limit + inset : qBound(qMin(300, limit), needed + 6, limit));
		}
	} else if (m_searching) {
		size.setWidth(qMin(392, available.width()));
		int rows = 0;
		for (int i = 0; i < qlwIcons->count(); ++i)
			if (!qlwIcons->item(i)->isHidden())
				rows += qlwIcons->sizeHintForRow(i);
		const int results = searchSettings->text().trimmed().isEmpty() ? 0 : qMax(56, rows) + 10;
		size.setHeight(qMin(limit, gridLayout->itemAtPosition(0, 0)->minimumSize().height() + results
									   + (m_dirty ? horizontalLayout->sizeHint().height() : 0)));
	}
	updatePanelMask();
	QRect destination(QPoint(), size);
	destination.moveTopLeft(QPoint((available.width() - size.width()) / 2, inset));
	auto *motion = findChild< QPropertyAnimation * >(QStringLiteral("panelResize"), Qt::FindDirectChildrenOnly);
	if (!motion) {
		motion = new QPropertyAnimation(this, "geometry", this);
		motion->setObjectName(QStringLiteral("panelResize"));
		motion->setDuration(190);
		motion->setEasingCurve(QEasingCurve::OutCubic);
	}
	if (motion->state() == QAbstractAnimation::Running && motion->endValue().toRect() == destination)
		return;
	motion->stop();
	if (isVisible() && geometry() != destination && style()->styleHint(QStyle::SH_Widget_Animate)
		&& (m_confirm || width() == size.width() || (m_details < 0 && width() <= 540 && size.width() <= 540))) {
		motion->setStartValue(geometry());
		motion->setEndValue(destination);
		motion->start();
	} else
		setGeometry(destination);
}

int ConfigDialog::execPanel() {
	QWidget *host = m_shade->parentWidget();
	positionPanel();
	m_shade->show();
	m_shade->raise();
	host->installEventFilter(this);
	m_shade->installEventFilter(this);
	const auto focusGuard = connect(qApp, &QApplication::focusChanged, this, [this, host](QWidget *, QWidget *now) {
		if (now && isEnabled() && isVisible() && now->window() == host && now != this && !isAncestorOf(now))
			(backButton->isVisible() ? backButton : m_searchButton)->setFocus();
	});
	(m_searching ? static_cast< QWidget * >(searchSettings) : m_searchButton)->setFocus();
	if (style()->styleHint(QStyle::SH_Widget_Animate) && height() < host->height()) {
		auto *enter = new QPropertyAnimation(this, "pos", this);
		enter->setStartValue(pos() + QPoint(0, 9));
		enter->setEndValue(pos());
		enter->setDuration(210);
		enter->setEasingCurve(QEasingCurve::OutCubic);
		enter->start(QAbstractAnimation::DeleteWhenStopped);
	}
	const int resultCode = exec();
	disconnect(focusGuard);
	host->removeEventFilter(this);
	m_shade->removeEventFilter(this);
	m_shade->hide();
	return resultCode;
}

bool ConfigDialog::eventFilter(QObject *object, QEvent *event) {
	if ((object == backButton || object == m_searchButton || object == m_closeButton)
		&& (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut
			|| event->type() == QEvent::MouseButtonPress)) {
		auto *button = static_cast< QToolButton * >(object);
		const auto reason =
			event->type() == QEvent::FocusIn ? static_cast< QFocusEvent * >(event)->reason() : Qt::OtherFocusReason;
		const bool keyboard =
			reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason || reason == Qt::ShortcutFocusReason;
		if (button->property("keyboardFocus").toBool() != keyboard) {
			button->setProperty("keyboardFocus", keyboard);
			button->setStyleSheet(button->styleSheet());
		}
	}
	if (event->type() == QEvent::LayoutRequest && m_category >= 0 && !m_confirm) {
		auto *page = qobject_cast< QScrollArea * >(qswPages->currentWidget());
		if (page && object == page->widget())
			positionPanel();
	}
	if (object == m_shade && event->type() == QEvent::MouseButtonPress) {
		auto *mouse = static_cast< QMouseEvent * >(event);
		if (mouse->button() == Qt::LeftButton && !mask().contains(mapFromParent(mouse->position().toPoint()))) {
			if (auto *picker = findChild< QWidget * >(QStringLiteral("settingsPicker"))) {
				picker->close();
				return true;
			}
			reject();
			return true;
		}
	}
	if (object == searchSettings && event->type() == QEvent::KeyPress) {
		const int key = static_cast< QKeyEvent * >(event)->key();
		if (key == Qt::Key_Up || key == Qt::Key_Down) {
			const int step = key == Qt::Key_Down ? 1 : -1;
			for (int i = qlwIcons->currentRow() + step; i >= 0 && i < qlwIcons->count(); i += step) {
				if (!qlwIcons->item(i)->isHidden()) {
					qlwIcons->setCurrentRow(i);
					qlwIcons->scrollToItem(qlwIcons->item(i));
					break;
				}
			}
			return true;
		}
	}
	if (m_shade && object == m_shade->parentWidget()) {
		if (event->type() == QEvent::Resize)
			positionPanel();
		else if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange) {
			// Qt resolves palette() in local style sheets before ApplicationPalette
			// has installed the new theme. Refresh the panel after that event.
			QTimer::singleShot(0, this, [this]() {
				if (!isVisible())
					return;
				setStyleSheet(styleSheet());
				if (m_quick) {
					auto *body = m_quick->findChild< QWidget * >(QStringLiteral("quickSettings"));
					if (body)
						body->setStyleSheet(body->styleSheet());
				}
				setPanelColors(qApp->palette());
				const char *paths[] = { nullptr,   micPath,   videoPath, chatPath, keysPath,
										themePath, globePath, lockPath,  plugPath, tunePath };
				for (int row = Voice; row <= Advanced; ++row)
					qlwIcons->item(row)->setIcon(outlineIcon(paths[row], qApp->palette().highlight().color()));
			});
		} else if (event->type() == QEvent::Close) {
			if (m_dirty) {
				event->ignore();
				reject();
				return true;
			}
			QDialog::reject();
		}
	}
	return QDialog::eventFilter(object, event);
}

void ConfigDialog::filterPages(const QString &text) {
	const auto words = searchWords(text);
	qlwIcons->setProperty("searchActive", !words.isEmpty());
	if (m_searching && !words.isEmpty() && qlwIcons->count() == Advanced + 1) {
		indexForm(qlwIcons, Input, QStringLiteral("AudioInput"),
				  QCoreApplication::translate("AudioInputDialog", "Audio Input"), Voice);
		indexForm(qlwIcons, Output, QStringLiteral("AudioOutput"),
				  QCoreApplication::translate("AudioOutputDialog", "Audio Output"), Voice);
		indexForm(qlwIcons, Interface, QStringLiteral("LookConfig"),
				  QCoreApplication::translate("LookConfig", "User Interface"), Appearance);
		indexForm(qlwIcons, Keys, QStringLiteral("GlobalShortcut"), tr("Shortcuts"), Shortcuts);
		indexForm(qlwIcons, Messages, QStringLiteral("Log"), QCoreApplication::translate("LogConfig", "Messages"),
				  Chat);
		indexForm(qlwIcons, NetworkPage, QStringLiteral("NetworkConfig"),
				  QCoreApplication::translate("NetworkConfig", "Network"), NetworkCategory);
		indexForm(qlwIcons, Extensions, QStringLiteral("PluginConfig"), tr("Plugins"), PluginsCategory);
		if (ConfigRegistrar::c_qmNew->contains(6000))
			indexForm(qlwIcons, 6000, QStringLiteral("Overlay"),
					  QCoreApplication::translate("OverlayConfig", "Overlay"), Advanced);
	}
	QListWidgetItem *first = nullptr;
	// Prefer a matching setting over a category matched only by a keyword.
	for (int row = qlwIcons->count() - 1; row >= 0; --row) {
		auto *item       = qlwIcons->item(row);
		const auto terms = searchWords(row <= Advanced && first ? item->text() : item->data(Qt::UserRole).toString());
		const bool match = words.isEmpty()
							   ? !m_searching && row <= Advanced
							   : std::all_of(words.cbegin(), words.cend(), [&](const QString &word) {
									 return std::any_of(terms.cbegin(), terms.cend(),
														[&](const QString &term) { return term.startsWith(word); });
								 });
		item->setHidden(!match);
		if (match)
			first = item;
	}
	auto *empty = qlwIcons->findChild< QLabel * >(QStringLiteral("emptySearch"));
	if (!empty) {
		empty = new QLabel(tr("No matching settings"), qlwIcons->viewport());
		empty->setObjectName(QStringLiteral("emptySearch"));
		empty->move(24, 12);
		empty->adjustSize();
	}
	empty->setVisible(!first && !text.trimmed().isEmpty());
	if (first && (m_searching || !qlwIcons->currentItem() || qlwIcons->currentItem()->isHidden()))
		qlwIcons->setCurrentItem(first);
	updateNavigation();
}

void ConfigDialog::setPanelColors(const QPalette &colors) {
	m_panelBackground = colors.window().color();
	const auto ink    = colors.windowText().color();
	m_closeButton->setIcon(outlineIcon(closePath, ink));
	const auto icon = outlineIcon(searchPath, ink);
	m_searchButton->setIcon(icon);
	searchSettings->findChild< QAction * >(QStringLiteral("searchMagnifier"))->setIcon(icon);
	backButton->setIcon(outlineIcon(backPath, ink));
	pageTitle->setStyleSheet(
		QStringLiteral("background:transparent; color:%1; font-size:17px; font-weight:600; padding-left:8px;")
			.arg(ink.name()));
	dialogButtonBox->button(QDialogButtonBox::Ok)
		->setStyleSheet(QStringLiteral("QPushButton {background:%1; color:%2; border:none; border-radius:9px; "
									   "padding:8px 9px; font-size:14px; font-weight:600;}")
							.arg(colors.highlight().color().name(), colors.highlightedText().color().name()));
	dialogButtonBox->button(QDialogButtonBox::Apply)
		->setStyleSheet(QStringLiteral("QPushButton {background:transparent; color:%1; border:none; border-radius:9px; "
									   "padding:8px 8px; font-size:14px; font-weight:600;}")
							.arg(colors.highlight().color().name()));
	dialogButtonBox->button(QDialogButtonBox::Cancel)
		->setStyleSheet(QStringLiteral("QPushButton {background:transparent; color:%1; border:none; border-radius:9px; "
									   "padding:8px 9px; font-size:14px;}")
							.arg(ink.name()));
	update();
}

void ConfigDialog::paintEvent(QPaintEvent *) {
	QPainter painter(this);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setBrush(m_panelBackground);
	painter.setPen(Qt::NoPen);
	painter.drawRoundedRect(rect(), 16, 16);
}

void ConfigDialog::updateNavigation() {
	const bool home = m_category < 0;
	backButton->setVisible(!home || m_searching);
	m_searchButton->setVisible(home && !m_searching);
	const bool search = home && m_searching;
	const int inset   = search ? 8 : 16;
	heading->setContentsMargins(inset, 12, inset, 12);
	heading->setSpacing(search ? 6 : 12);
	searchSettings->setVisible(search);
	qlwIcons->setVisible(home && (!search || !searchSettings->text().trimmed().isEmpty()));
	qswPages->setVisible(!home);
	resetMenu->setVisible(m_details >= 0);
	dialogButtonBox->button(QDialogButtonBox::Apply)->setVisible(m_details >= 0);
	dialogButtonBox->setVisible(m_dirty);
	const int padding = m_dirty ? 8 : 0;
	horizontalLayout->setContentsMargins(12, padding, 12, padding);
	pageTitle->setText(search ? tr("Search") : home ? tr("Settings") : qlwIcons->item(m_category)->text());
	positionPanel();
}

void ConfigDialog::markChanged() {
	const bool wasDirty = m_dirty;
	m_dirty             = qmWidgets.contains(6000) && s.os != Global::get().s.os;
	for (auto i = m_savedValues.cbegin(); !m_dirty && i != m_savedValues.cend(); ++i)
		m_dirty = editorValues(i.key()) != i.value();
	horizontalLayout->setContentsMargins(12, m_dirty ? 8 : 0, 12, m_dirty ? 8 : 0);
	dialogButtonBox->setVisible(m_dirty);
	if (wasDirty != m_dirty && isVisible() && !m_confirm)
		positionPanel();
}

void ConfigDialog::showHome() {
	m_details  = -1;
	m_category = -1;
	qswPages->hide();
	updateListView();
	updateNavigation();
	(m_searching ? static_cast< QWidget * >(searchSettings) : m_searchButton)->setFocus();
}

void ConfigDialog::resizeEvent(QResizeEvent *event) {
	QDialog::resizeEvent(event);
	updatePanelMask();
}

void ConfigDialog::updatePanelMask() {
	QRectF bounds(rect());
	if (m_category >= 0 && !m_confirm && !m_dirty) {
		auto *page = qobject_cast< QScrollArea * >(qswPages->currentWidget());
		if (page && page->widget()) {
			const int margin = page->widget()->contentsMargins().bottom();
			auto *bar        = page->verticalScrollBar();
			if (margin && bar->maximum() > 0)
				bounds.setBottom(bounds.bottom() + qMin(16, bar->maximum() - bar->value() - margin));
		}
	}
	// Child viewports and sliding snapshots can paint over the panel background.
	QPainterPath outline;
	outline.addRoundedRect(bounds, 16, 16);
	setMask(QRegion(outline.toFillPolygon().toPolygon()));
}

void ConfigDialog::keyPressEvent(QKeyEvent *event) {
	if (event->key() == Qt::Key_Escape && backButton->isVisible())
		backButton->click();
	else
		QDialog::keyPressEvent(event);
}

ConfigWidget *ConfigDialog::loadPage(int priority) {
	if (qmWidgets.contains(priority))
		return qmWidgets.value(priority);
	const auto create = ConfigRegistrar::c_qmNew->value(priority);
	if (!create)
		return nullptr;
	ConfigWidget *cw = create(s);
	{
		QMutexLocker lock(&s_existingWidgetsMutex);
		s_existingWidgets.insert(cw->getName(), cw);
	}
	// Don't measure a hidden full editor when only its data is needed.
	// In particular that forces font fallback for the entire language list.
	cw->setParent(this);
	cw->hide();
	qmWidgets.insert(priority, cw);
	cw->load(Global::get().s);
	m_savedValues.insert(cw, editorValues(cw));
	for (auto *button : cw->findChildren< QAbstractButton * >())
		connect(button, &QAbstractButton::clicked, this, &ConfigDialog::markChanged);
	for (auto *combo : cw->findChildren< QComboBox * >())
		// Showing the audio editor repopulates echo options without user input.
		connect(combo,
				combo->objectName() == QStringLiteral("qcbEcho") ? &QComboBox::activated
																 : &QComboBox::currentIndexChanged,
				this, &ConfigDialog::markChanged);
	for (auto *slider : cw->findChildren< QSlider * >())
		connect(slider, &QSlider::valueChanged, this, &ConfigDialog::markChanged);
	for (auto *spin : cw->findChildren< QSpinBox * >())
		connect(spin, &QSpinBox::valueChanged, this, &ConfigDialog::markChanged);
	for (auto *spin : cw->findChildren< QDoubleSpinBox * >())
		connect(spin, &QDoubleSpinBox::valueChanged, this, &ConfigDialog::markChanged);
	for (auto *line : cw->findChildren< QLineEdit * >())
		if (line->objectName() != QStringLiteral("themeSearch"))
			connect(line, &QLineEdit::textEdited, this, &ConfigDialog::markChanged);
	for (auto *view : cw->findChildren< QAbstractItemView * >()) {
		if (!qobject_cast< QTreeWidget * >(view) && !qobject_cast< QListWidget * >(view))
			continue;
		auto *model = view->model();
		connect(model, &QAbstractItemModel::rowsInserted, this, &ConfigDialog::markChanged);
		connect(model, &QAbstractItemModel::rowsRemoved, this, &ConfigDialog::markChanged);
		connect(model, &QAbstractItemModel::dataChanged, this, &ConfigDialog::markChanged);
	}
	for (auto *view : cw->findChildren< QGraphicsView * >())
		if (view->scene())
			connect(view->scene(), &QGraphicsScene::changed, this, &ConfigDialog::markChanged);
	for (auto *list : cw->findChildren< QListWidget * >())
		connect(list, &QListWidget::currentItemChanged, this, &ConfigDialog::markChanged);
	return cw;
}

void ConfigDialog::openDetails(int priority) {
	auto *cw = loadPage(priority);
	if (!cw)
		return;
	beginTransition(qlwIcons->isVisible() ? static_cast< QWidget * >(qlwIcons) : qswPages);
	if (!qhPages.contains(cw)) {
		prepareEditor(cw, this, priority == Input || priority == Output);
		if (priority == Input)
			prepareAudioInput(cw);
		if (auto *messages = qobject_cast< LogConfig * >(cw))
			prepareNotifications(messages, this);
		auto *scroll = new QScrollArea();
		new WidgetMotion::WheelScroll(scroll);
		scroll->setFrameShape(QFrame::NoFrame);
		scroll->setWidgetResizable(true);
		scroll->setStyleSheet(QStringLiteral("QScrollArea {background:transparent; border:none;}")
							  + PanelStyle::scrollBars()
							  + QStringLiteral("QScrollBar::handle:vertical {background:rgba(128,128,128,100);}"));
		scroll->setWidget(cw);
		connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, this, &ConfigDialog::updatePanelMask);
		connect(scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, &ConfigDialog::updatePanelMask);
		cw->installEventFilter(this);
		qhPages.insert(cw, scroll);
		qswPages->addWidget(scroll);
		cw->show();
	}
	m_details = priority;
	qswPages->setCurrentWidget(qhPages.value(cw));
	updateNavigation();
	pageTitle->setText(cw->title());
	animatePage(qswPages, 1);
}

ConfigDialog::~ConfigDialog() {
	{
		QMutexLocker lock(&s_existingWidgetsMutex);
		s_existingWidgets.clear();
	}

	// Destroy editors while their Settings reference is still valid.
	qDeleteAll(qmWidgets);
}

ConfigWidget *ConfigDialog::getConfigWidget(const QString &name) {
	QMutexLocker lock(&s_existingWidgetsMutex);

	return s_existingWidgets.value(name, nullptr);
}

void ConfigDialog::on_pageButtonBox_clicked(QAbstractButton *b) {
	ConfigWidget *conf = qobject_cast< ConfigWidget * >(qswPages->currentWidget());
	if (!conf) {
		QScrollArea *qsa = qobject_cast< QScrollArea * >(qswPages->currentWidget());
		if (qsa)
			conf = qobject_cast< ConfigWidget * >(qsa->widget());
	}
	if (!conf)
		return;
	switch (pageButtonBox->standardButton(b)) {
		case QDialogButtonBox::RestoreDefaults: {
			Settings def;
			conf->load(def);
			break;
		}
		case QDialogButtonBox::Reset: {
			conf->load(Global::get().s);
			break;
		}
		// standardButton returns NoButton for any custom buttons. The only custom button
		// in the pageButtonBox is the one for resetting all settings.
		case QDialogButtonBox::NoButton: {
			// Ask for confirmation before resetting **all** settings
			QMessageBox msgBox;
			msgBox.setIcon(QMessageBox::Question);
			msgBox.setText(QObject::tr("Reset all settings?"));
			msgBox.setInformativeText(QObject::tr("Do you really want to reset all settings (not only the ones "
												  "currently visible) to their default value?"));
			msgBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
			msgBox.setDefaultButton(QMessageBox::No);

			if (msgBox.exec() == QMessageBox::Yes) {
				for (int priority : ConfigRegistrar::c_qmNew->keys())
					loadPage(priority);
				Settings defaultSetting;
				for (ConfigWidget *cw : qmWidgets) {
					cw->load(defaultSetting);
				}
			}
			break;
		}
		default:
			break;
	}
	markChanged();
}

void ConfigDialog::on_dialogButtonBox_clicked(QAbstractButton *b) {
	switch (dialogButtonBox->standardButton(b)) {
		case QDialogButtonBox::Apply: {
			apply();
			break;
		}
		default:
			break;
	}
}

void ConfigDialog::updateListView() {
	const auto profiles = LocalProfiles::get();
	const QString name  = profiles.entries.isEmpty() ? QString() : profiles.current().name;
	const auto style    = Themes::getConfiguredStyle(s);
	QString themeLabel  = style ? style->themeName + QLatin1Char(' ') + style->name : QString();
	QString language    = s.qsLanguage.isEmpty() ? tr("System default") : QLocale(s.qsLanguage).nativeLanguageName();
	if (auto *look = qmWidgets.value(Interface)) {
		auto *tabs    = look->findChild< QTabWidget * >(QStringLiteral("themePages"));
		auto *gallery = tabs->currentWidget()->findChild< QListWidget * >();
		if (gallery && gallery->currentItem())
			themeLabel = gallery->currentItem()->text();
		language = look->findChild< QComboBox * >(QStringLiteral("qcbLanguage"))->currentText();
	}
	const auto refreshProfile = [&]() {
		auto *item = qlwIcons->item(Profile);
		item->setText(name.isEmpty() ? tr("My profile") : name);
		item->setData(Qt::UserRole,
					  QStringList{ item->text(), tr("Edit profile"), tr("Username About me") }.join(QLatin1Char(' ')));
		const auto bytes = profiles.entries.isEmpty() ? QByteArray() : profiles.current().avatar;
		qlwIcons->item(Profile)->setIcon(Avatar::displayIcon(bytes.isEmpty() ? QIcon() : Avatar(bytes).frame(false)));
	};
	if (qlwIcons->count()) {
		refreshProfile();
		if (!themeLabel.isEmpty())
			qlwIcons->item(Appearance)->setData(Qt::UserRole + 1, themeLabel);
		qlwIcons->item(Language)->setData(Qt::UserRole + 1, language);
		return;
	}
	auto add = [this](QString title, const char *path, QString hint, QString words) {
		auto *item = new QListWidgetItem(title, qlwIcons);
		if (path)
			item->setIcon(outlineIcon(path, palette().highlight().color()));
		item->setData(Qt::UserRole, QString(title + QLatin1Char(' ') + hint + QLatin1Char(' ') + words));
		item->setData(Qt::UserRole + 1, hint);
	};
	add(name.isEmpty() ? tr("My profile") : name, nullptr, tr("Edit profile"), tr("Username About me"));
	refreshProfile();
	add(tr("Voice & audio"), micPath, {},
		tr("Microphone Speakers Transmit Noise suppression Output volume Audio Input Audio Output"));
	add(tr("Camera & screen sharing"), videoPath, {}, tr("Video Share sound Stream volume"));
	add(tr("Chat & notifications"), chatPath, {}, tr("Messages Sounds Text to speech"));
	add(tr("Shortcuts"), keysPath, {}, tr("Push to talk Toggle mute Toggle deafen"));
	add(tr("Appearance"), themePath, themeLabel, tr("Theme Channel sidebar Themed title bar User interface"));
	add(tr("Language"), globePath, language, {});
	add(tr("Privacy & network"), lockPath, {}, tr("Show public servers Use TCP only Proxy"));
	add(tr("Plugins"), plugPath, {}, tr("Positional audio"));
	add(tr("Advanced"), tunePath, {}, tr("Developer menu Always on top Overlay"));
	filterPages(searchSettings->text());
}


void ConfigDialog::openCategory(int row) {
	if (row == Profile) {
		setEnabled(false);
		emit editProfileRequested();
		setEnabled(true);
		s.qsUsername = Global::get().s.qsUsername;
		updateListView();
		qlwIcons->setFocus();
		return;
	}
	if (row == Language) {
		auto *look = static_cast< LookConfig * >(loadPage(Interface));
		look->populateLanguages();
		auto *source = look->findChild< QComboBox * >(QStringLiteral("qcbLanguage"));
		auto *picker = new SettingsChoice::Picker(this, source, qlwIcons, tr("Language"), tr("Search"));
		connect(source, &QComboBox::currentTextChanged, picker,
				[this](const QString &value) { qlwIcons->item(Language)->setData(Qt::UserRole + 1, value); });
		return;
	}
	const bool returning = m_details >= 0;
	beginTransition(returning ? static_cast< QWidget * >(qswPages) : qlwIcons);
	m_category = row;
	m_details  = -1;
	if (m_quick) {
		qswPages->removeWidget(m_quick);
		delete m_quick;
	}
	auto *area = new QScrollArea;
	new WidgetMotion::WheelScroll(area);
	m_quick = area;
	area->setFrameShape(QFrame::NoFrame);
	area->setWidgetResizable(true);
	auto *body = new QWidget;
	body->setObjectName(QStringLiteral("quickSettings"));
	body->setStyleSheet(
		QStringLiteral("QWidget#quickSettings {background:palette(window);}"
					   "#quickSettings QLabel, #quickSettings QCheckBox {font-size:15px; background:transparent;}"
					   "#quickSettings QLineEdit, #quickSettings QComboBox {background:palette(base); border:0; "
					   "border-radius:8px; padding:8px;}"
					   "#quickSettings QPushButton {text-align:left; border:none; border-radius:8px; padding:10px;}"
					   "#quickSettings QPushButton:hover {background:palette(button);}"));
	area->setWidget(body);
	connect(area->verticalScrollBar(), &QScrollBar::valueChanged, this, &ConfigDialog::updatePanelMask);
	connect(area->verticalScrollBar(), &QScrollBar::rangeChanged, this, &ConfigDialog::updatePanelMask);
	body->installEventFilter(this);
	auto *layout = new QVBoxLayout(body);
	layout->setContentsMargins(22, 0, 22, 10);
	layout->setSpacing(3);
	layout->setAlignment(Qt::AlignTop);
	auto line = [layout](const QString &title, QWidget *control) {
		auto *box   = new QHBoxLayout;
		auto *label = new QLabel(title);
		label->setMinimumHeight(43);
		label->setWordWrap(true);
		label->setBuddy(control);
		control->setAccessibleName(title);
		control->setMinimumWidth(0);
		control->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
		box->addWidget(label, 10);
		box->addWidget(control, 11);
		layout->addLayout(box);
	};
	auto link = [layout](const QString &label) {
		auto *button = new SettingsLink(label);
		layout->addWidget(button);
		return button;
	};
	auto more = [this, link](int priority, const QString &title) {
		if (ConfigRegistrar::c_qmNew->contains(priority))
			connect(link(title), &QPushButton::clicked, this, [this, priority]() { openDetails(priority); });
	};
	auto choice = [this, layout](ConfigWidget *page, const QString &key, const QString &title) {
		if (auto *source = page->findChild< QComboBox * >(key))
			layout->addWidget(new SettingsChoice::Row(this, source, title));
	};
	auto toggle = [layout](ConfigWidget *page, const QString &key, const QString &title, bool inverse = false) {
		auto *source = page->findChild< QCheckBox * >(key);
		if (!source)
			return;
		auto *button = new SettingsSwitch(title.isEmpty() ? source->text() : title);
		button->setChecked(source->isChecked() != inverse);
		button->setEnabled(source->isEnabled());
		connect(button, &QAbstractButton::clicked, source, [source, inverse](bool on) {
			if (source->isChecked() != (on != inverse))
				source->click();
		});
		connect(source, &QAbstractButton::toggled, button,
				[button, inverse](bool on) { button->setChecked(on != inverse); });
		layout->addWidget(button);
	};
	auto volume = [line](QSlider *source, const QString &title) {
		if (!source)
			return;
		auto *slider = new QSlider(Qt::Horizontal);
		slider->setStyleSheet(QStringLiteral(
			"QSlider:horizontal {margin:0; padding:0;} QSlider::groove:horizontal {height:4px; "
			"background:palette(mid); border:none; border-radius:2px;} QSlider::sub-page:horizontal "
			"{background:palette(highlight); border-radius:2px;} QSlider::handle:horizontal {width:16px; height:16px; "
			"margin:-6px 0; border-radius:8px; border:none; background:palette(highlight);}"));
		slider->setRange(source->minimum(), source->maximum());
		slider->setValue(source->value());
		connect(slider, &QSlider::valueChanged, source, &QSlider::setValue);
		connect(source, &QSlider::valueChanged, slider, &QSlider::setValue);
		line(title, slider);
	};
	switch (row) {
		case Voice: {
			auto *output = loadPage(Output);
			auto *input  = loadPage(Input);
			auto section = [layout](const QString &title) {
				auto *label = new QLabel(title);
				label->setStyleSheet(QStringLiteral("QLabel {font-weight:600; padding-top:10px; font-size:14px;}"));
				layout->addWidget(label);
			};
			section(tr("Speakers"));
			choice(output, QStringLiteral("qcbDevice"),
				   output->findChild< QLabel * >(QStringLiteral("qliDevice"))->text());
			volume(output->findChild< QSlider * >(QStringLiteral("qsVolume")), tr("Output volume"));
			layout->addSpacing(12);
			section(tr("Microphone"));
			choice(input, QStringLiteral("qcbDevice"),
				   input->findChild< QLabel * >(QStringLiteral("qliDevice"))->text());
			auto *meter = new AudioBar;
			meter->setProperty("segmented", true);
			meter->setFixedHeight(24);
			meter->iBelow = meter->iAbove = 0;
			meter->iValue                 = 0;
			layout->addWidget(meter);
			auto *levelTimer = new QTimer(meter);
			connect(levelTimer, &QTimer::timeout, meter, [meter] {
				if (!meter->isVisible())
					return;
				const auto ai   = Global::get().ai;
				const int level = ai ? static_cast< int >((32767.f / 96.f) * (96.f + ai->dPeakCleanMic) + .5f) : 0;
				if (meter->iValue != level) {
					meter->iValue = level;
					meter->update();
				}
			});
			levelTimer->start(40);
			layout->addSpacing(12);
			choice(input, QStringLiteral("qcbTransmit"), tr("Transmit"));
			auto *off   = input->findChild< QAbstractButton * >(QStringLiteral("qrbNoiseSupDeactivated"));
			auto *speex = input->findChild< QAbstractButton * >(QStringLiteral("qrbNoiseSupSpeex"));
			if (off && speex) {
				auto *noise    = new SettingsSwitch(tr("Noise suppression"));
				auto *previous = speex;
				for (auto *option : off->parentWidget()->findChildren< QAbstractButton * >())
					if (option != off && option->isChecked()
						&& option->objectName().startsWith(QLatin1String("qrbNoiseSup")))
						previous = option;
				noise->setChecked(!off->isChecked());
				connect(noise, &QCheckBox::clicked, input,
						[off, previous](bool enabled) { (enabled ? previous : off)->click(); });
				layout->addWidget(noise);
			}

			toggle(input, QStringLiteral("qcbMuteCue"), {});
			toggle(input, QStringLiteral("qcbPushWindow"), {});
			layout->addSpacing(12);
			more(Input, input->title());
			more(Output, output->title());
			break;
		}
		case Camera: {
			for (auto *action : sharingActions) {
				auto *button = link(action->text());
				button->setEnabled(action->isEnabled());
				connect(button, &QPushButton::clicked, action, &QAction::trigger);
				connect(action, &QAction::changed, button, [action, button]() {
					button->setText(action->text());
					button->setEnabled(action->isEnabled());
				});
			}
			auto *host = m_shade->parentWidget();
			if (auto *sound = host->findChild< QAction * >(QStringLiteral("shareSoundAction"))) {
				auto *share = new SettingsSwitch(tr("Share sound"));
				share->setChecked(sound->isChecked());
				share->setVisible(sound->isVisible());
				connect(share, &QCheckBox::clicked, sound, &QAction::setChecked);
				connect(sound, &QAction::toggled, share, &QCheckBox::setChecked);
				connect(sound, &QAction::visibleChanged, share,
						[sound, share]() { share->setVisible(sound->isVisible()); });
				layout->addWidget(share);
			}
			for (auto *slider : host->findChildren< QSlider * >(QStringLiteral("streamVolume")))
				volume(slider, tr("Stream volume"));
			if (sharingActions.isEmpty()) {
				auto *info = new QLabel(tr("Connect to a server with video enabled to share your camera or screen."));
				info->setWordWrap(true);
				layout->addWidget(info);
			}
			break;
		}
		case Chat: {
			auto *chat = loadPage(Messages);
#ifndef USE_NO_TTS
			toggle(chat, QStringLiteral("qcbEnableTTS"), tr("Text to speech"));
#endif
			volume(chat->findChild< QSlider * >(QStringLiteral("qsNotificationVolume")), tr("Notification volume"));
			volume(chat->findChild< QSlider * >(QStringLiteral("qsCueVolume")), tr("Sound volume"));
			toggle(chat, QStringLiteral("qcb24HourClock"), {});
			toggle(chat, QStringLiteral("qcbWhisperFriends"), {});
			more(Messages, chat->title());
			break;
		}
		case Shortcuts:
			more(Keys, tr("Edit shortcuts"));
			break;
		case Appearance: {
			auto *look = loadPage(Interface);
			area->setStyleSheet(QStringLiteral("QScrollArea {background:transparent; border:none;}")
								+ PanelStyle::scrollBars());
			area->viewport()->setAutoFillBackground(false);
			area->verticalScrollBar()->setStyleSheet(
				QStringLiteral("QScrollBar::handle:vertical {background:rgba(128,128,128,100);}"));
			toggle(look, QStringLiteral("followSystem"), tr("Follow system theme"));
			auto *tabs      = look->findChild< QTabWidget * >(QStringLiteral("themePages"));
			auto *automatic = look->findChild< QCheckBox * >(QStringLiteral("followSystem"));
			auto *slotsBar  = new QTabBar;
			new WidgetMotion::TabIndicator(slotsBar);
			slotsBar->addTab(tr("Light theme"));
			slotsBar->addTab(tr("Dark theme"));
			slotsBar->setDrawBase(false);
			slotsBar->setCurrentIndex(tabs->currentIndex());
			slotsBar->setVisible(automatic->isChecked());
			connect(automatic, &QCheckBox::toggled, slotsBar, &QTabBar::setVisible);
			connect(slotsBar, &QTabBar::currentChanged, tabs, &QTabWidget::setCurrentIndex);
			layout->addWidget(slotsBar);
			auto *search = new QLineEdit;
			new WidgetMotion::FocusLine(search);
			search->setPlaceholderText(tr("Find a theme"));
			search->setClearButtonEnabled(true);
			auto *tools  = new QHBoxLayout;
			auto *expand = new QPushButton(tr("Show all themes"));
			expand->setCheckable(true);
			tools->addWidget(search, 1);
			tools->addWidget(expand);
			layout->addLayout(tools);
			auto *gallery = new InlineThemeGallery;
			connect(expand, &QPushButton::toggled, gallery, [this, expand, gallery](bool open) {
				expand->setText(open ? tr("Show fewer") : tr("Show all themes"));
				gallery->expanded = open;
				gallery->fitRows();
			});
			gallery->setStyleSheet(QStringLiteral("QListWidget {padding:0; margin:0; border:0; background:transparent;}"
												  "QListWidget::item {padding:0; margin:0; border:none;}")
								   + PanelStyle::scrollBars()
								   + QStringLiteral("QScrollBar::handle:vertical {background:rgba(128,128,128,100);}"));
			gallery->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
			gallery->setItemDelegate(new ThemeTileDelegate(gallery));
			new WidgetMotion::ControlFeedback(gallery->viewport(), gallery);
			layout->addWidget(gallery);
			auto source = [look, tabs]() {
				return look->findChild< QListWidget * >(tabs->currentIndex() ? QStringLiteral("darkGallery")
																			 : QStringLiteral("lightGallery"));
			};
			// Reuse the gallery's implicitly shared icons. Qt rasterizes only the
			// visible previews, at the display's actual device pixel ratio.
			auto *items = source();
			for (int i = 0; i < items->count(); ++i)
				gallery->addItem(items->item(i)->clone());
			gallery->setCurrentRow(source()->currentRow());
			auto *noMatches = new QLabel(tr("No matching themes"), gallery->viewport());
			noMatches->move(8, 12);
			noMatches->hide();
			connect(search, &QLineEdit::textChanged, gallery, [gallery, noMatches, expand](const QString &text) {
				gallery->query = text.trimmed();
				expand->setVisible(gallery->query.isEmpty());
				noMatches->setVisible(!gallery->filter(text));
				gallery->fitRows();
			});
			connect(tabs, &QTabWidget::currentChanged, this, &ConfigDialog::markChanged);
			connect(tabs, &QTabWidget::currentChanged, gallery, [source, gallery]() {
				const QSignalBlocker blocker(gallery);
				gallery->setCurrentRow(source()->currentRow());
				gallery->fitRows();
			});
			// Stage the choice in the editor. Only Save or Apply changes the live theme.
			connect(gallery, &QListWidget::currentItemChanged, gallery, [source, gallery, area]() {
				const auto rect = gallery->visualItemRect(gallery->currentItem());
				area->ensureVisible(0, gallery->y() + rect.center().y(), 0, rect.height() / 2);
				const auto value = gallery->currentIndex().data(Qt::UserRole);
				for (int i = 0; i < source()->count(); ++i) {
					if (source()->item(i)->data(Qt::UserRole).value< ThemeInfo::StyleInfo >()
						== value.value< ThemeInfo::StyleInfo >()) {
						source()->setCurrentRow(i);
						break;
					}
				}
			});
			toggle(look, QStringLiteral("qcbSidebarLayout"), tr("Channel sidebar"));
			toggle(look, QStringLiteral("qcbCustomTitleBar"), tr("Themed title bar"));
			more(Interface, look->title());
			toggle(look, QStringLiteral("qcbShowUserCount"), {});
			toggle(look, QStringLiteral("qcbRestoreWindowState"), {});
			break;
		}
		case NetworkCategory: {
			auto *net = loadPage(NetworkPage);
			toggle(net, QStringLiteral("qcbDisablePublicList"), tr("Show public servers"), true);
			toggle(net, QStringLiteral("qcbTcpMode"), tr("Use TCP only"));
			toggle(net, QStringLiteral("qcbAutoReconnect"), {});
			toggle(net, QStringLiteral("qcbAutoConnect"), {});
			toggle(net, QStringLiteral("qcbQoS"), {});
			toggle(net, QStringLiteral("qcbHideOS"), {});
			choice(net, QStringLiteral("qcbType"), tr("Proxy"));
			more(NetworkPage, net->title());
			break;
		}
		case PluginsCategory:
			toggle(loadPage(Extensions), QStringLiteral("qcbTransmit"), tr("Positional audio"));
			more(Extensions, tr("Manage plugins"));
			break;
		case Advanced: {
			auto *look = loadPage(Interface);
			toggle(look, QStringLiteral("qcbEnableDeveloperMenu"), tr("Developer menu"));
			choice(look, QStringLiteral("qcbAlwaysOnTop"), tr("Always on top"));
			const QMap< int, QString > titles = {
				{ Input, QCoreApplication::translate("AudioInputDialog", "Audio Input") },
				{ Output, QCoreApplication::translate("AudioOutputDialog", "Audio Output") },
				{ Interface, QCoreApplication::translate("LookConfig", "User Interface") },
				{ Keys, tr("Shortcuts") },
				{ NetworkPage, QCoreApplication::translate("NetworkConfig", "Network") },
				{ Messages, QCoreApplication::translate("LogConfig", "Messages") },
				{ Extensions, tr("Plugins") }
			};
			for (int key : ConfigRegistrar::c_qmNew->keys())
				more(key, titles.contains(key) ? titles.value(key) : loadPage(key)->title());
			break;
		}
	}
	qswPages->addWidget(area);
	qswPages->setCurrentWidget(area);
	updateNavigation();
	backButton->setFocus();
	animatePage(qswPages, returning ? -1 : 1);
}

void ConfigDialog::reject() {
	if (m_confirm && sender() != dialogButtonBox) {
		backButton->click();
		return;
	}
	if (m_dirty && !m_confirm && sender() != dialogButtonBox && isVisible()) {
		m_confirm = new QLabel(tr("Save your changes before closing settings?"));
		m_confirm->setProperty("previous", qswPages->currentIndex());
		m_confirm->setProperty("title", pageTitle->text());
		m_confirm->setStyleSheet(QStringLiteral("background:transparent; color:palette(window-text); font-size:14px;"));
		static_cast< QLabel * >(m_confirm)->setWordWrap(true);
		m_confirm->setContentsMargins(24, 0, 24, 8);
		qswPages->addWidget(m_confirm);
		qswPages->setCurrentWidget(m_confirm);
		qlwIcons->hide();
		qswPages->show();
		resetMenu->hide();
		dialogButtonBox->button(QDialogButtonBox::Apply)->hide();
		m_searchButton->hide();
		searchSettings->hide();
		backButton->show();
		m_closeButton->hide();
		pageTitle->setWordWrap(true);
		pageTitle->setText(tr("Unsaved changes"));
		positionPanel();
		return;
	}
	fadeSettings(this);
	QDialog::reject();
}

void ConfigDialog::apply() {
	// Visiting Voice loads both editors. Restarting devices on an unrelated
	// save interrupts capture and clears the playback jitter buffers.
	const auto changed = [this](int key) {
		auto *editor = qmWidgets.value(key);
		return editor && editorValues(editor) != m_savedValues.value(editor);
	};
	const bool audioChanged     = changed(Input) || changed(Output);
	const bool shortcutsChanged = changed(Keys);
	if (audioChanged)
		Audio::stop();

	for (ConfigWidget *cw : qmWidgets) {
		if (!audioChanged && (cw == qmWidgets.value(Input) || cw == qmWidgets.value(Output)))
			continue;
		cw->save();
	}

	Global::get().s = s;

	for (ConfigWidget *cw : qmWidgets) {
		cw->accept();
	}

	if (!Global::get().s.bAttenuateOthersOnTalk)
		Global::get().bAttenuateOthers = false;

	if (shortcutsChanged || audioChanged)
		Global::get().iPushToTalk = 0;

	if (audioChanged)
		Audio::start();

	for (auto *cw : qmWidgets)
		m_savedValues[cw] = editorValues(cw);
	m_dirty = false;
	horizontalLayout->setContentsMargins(12, 0, 12, 0);
	dialogButtonBox->hide();
	emit settingsAccepted();
}

void ConfigDialog::accept() {
	if (!dialogButtonBox->button(QDialogButtonBox::Ok)->isEnabled())
		return;
	apply();

	// Save settings to disk
	Global::get().s.save();

	fadeSettings(this);
	QDialog::accept();
}
