// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once
#include "WidgetMotion.h"
#include <QDialog>
#include <QScrollArea>

namespace EditorPanel {
class Panel final : public QScrollArea {
public:
	Panel(QWidget *host, QWidget *shade, QDialog *editor) : QScrollArea(shade), m_host(host), m_editor(editor) {
		setFrameShape(QFrame::NoFrame);
		setAttribute(Qt::WA_NoMousePropagation);
		setWidgetResizable(true);
		editor->setParent(viewport(), Qt::Widget);
		setWidget(editor);
		host->installEventFilter(this);
		shade->installEventFilter(this);
		editor->installEventFilter(this);
		position();
	}

private:
	void position() {
		parentWidget()->setGeometry(m_host->rect());
		const QSize bounds = m_host->size() - QSize(24, 24);
		const QSize size   = QSize(454, m_editor->sizeHint().height()).boundedTo(bounds);
		QRect panel(QPoint(), size);
		panel.moveCenter(m_host->rect().center());
		setGeometry(panel);
		QPainterPath clip;
		clip.addRoundedRect(QRectF(rect()), 16, 16);
		setMask(QRegion(clip.toFillPolygon().toPolygon()));
	}
	bool eventFilter(QObject *object, QEvent *event) override {
		if ((object == m_host && event->type() == QEvent::Resize)
			|| (object == m_editor && event->type() == QEvent::LayoutRequest))
			position();
		if (object == parentWidget() && event->type() == QEvent::MouseButtonPress) {
			auto *mouse = static_cast< QMouseEvent * >(event);
			if (mouse->button() != Qt::LeftButton || geometry().contains(mouse->position().toPoint()))
				return false;
			m_editor->reject();
			return true;
		}
		return QScrollArea::eventFilter(object, event);
	}
	QWidget *m_host;
	QDialog *m_editor;
};



inline int run(QDialog *editor, QWidget *host, QWidget *focus, const QString &name) {
	WidgetMotion::Shade shade(host);
	shade.setObjectName(name);
	auto *owner = editor->parentWidget();
	editor->setMinimumWidth(0);
	editor->setStyleSheet(QStringLiteral(
		"QDialog { background: palette(window); }"
		"QLabel { background: transparent; }"
		"QLineEdit, QPlainTextEdit { background: palette(base); border: 1px solid transparent; border-radius: 8px; "
		"padding: 6px 9px; }"
		"QLineEdit:focus, QPlainTextEdit:focus { border-color: palette(highlight); }"
		"QPushButton, QToolButton { border: none; padding: 7px 10px; border-radius: 8px; background: transparent; }"
		"QPushButton:hover, QToolButton:hover { background: palette(button); }"
		"QPushButton:enabled { color: palette(highlight); }"
		"QPushButton#primarySave:enabled { background: palette(highlight); color: palette(highlighted-text); "
		"font-weight: bold; }"));
	Panel panel(host, &shade, editor);
	shade.show();
	shade.raise();
	focus->setFocus();
	const auto guard = QObject::connect(qApp, &QApplication::focusChanged, editor, [=](QWidget *, QWidget *now) {
		if (now && now->window() == host && editor->isVisible() && now != editor && !editor->isAncestorOf(now))
			focus->setFocus();
	});
	const int code   = editor->exec();
	QObject::disconnect(guard);
	panel.takeWidget();
	editor->setParent(owner, Qt::Dialog);
	return code;
}
} // namespace EditorPanel
