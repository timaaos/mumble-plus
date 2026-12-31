// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once
#include <QMouseEvent>

#include "WidgetMotion.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>

// Keep confirmations inside the main window and leave the caller's event loop free.
class ConfirmationPanel final : public QDialog {
public:
	ConfirmationPanel(QWidget *host, const QString &title, const QString &text, const QString &action)
		: QDialog(new WidgetMotion::Shade(host)), m_host(host) {
		setWindowFlags(Qt::Widget);
		setObjectName(QStringLiteral("confirmationPanel"));
		setAccessibleName(title);
		setStyleSheet(QStringLiteral("QDialog#confirmationPanel { background: palette(window); border-radius: 14px; }"
									 "QLabel, QDialogButtonBox { background: transparent; }"
									 "QPushButton { border: none; border-radius: 8px; padding: 8px 14px; }"
									 "QPushButton:hover { background: palette(button); }"
									 "QPushButton#confirm { color: palette(highlighted-text); background: "
									 "palette(highlight); font-weight: bold; }"));
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(22, 20, 22, 16);
		layout->setSpacing(14);
		auto *heading = new QLabel(title, this);
		heading->setTextFormat(Qt::PlainText);
		heading->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: bold;"));
		layout->addWidget(heading);
		auto *body = new QLabel(text, this);
		body->setTextFormat(Qt::PlainText);
		body->setWordWrap(true);
		layout->addWidget(body);
		auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, this);
		auto *confirm = buttons->addButton(action, QDialogButtonBox::AcceptRole);
		confirm->setObjectName(QStringLiteral("confirm"));
		layout->addWidget(buttons);
		connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
		connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
		connect(this, &QDialog::finished, parentWidget(), [shade = parentWidget()] {
			shade->hide();
			shade->deleteLater();
		});
		parentWidget()->installEventFilter(this);
		host->installEventFilter(this);
		position();
		parentWidget()->show();
		parentWidget()->raise();
		buttons->button(QDialogButtonBox::Cancel)->setFocus();
		connect(qApp, &QApplication::focusChanged, this, [this, buttons](QWidget *, QWidget *now) {
			if (now && isVisible() && now->window() == m_host && now != this && !isAncestorOf(now))
				buttons->button(QDialogButtonBox::Cancel)->setFocus();
		});
	}

private:
	void position() {
		parentWidget()->setGeometry(m_host->rect());
		setFixedWidth(qBound(200, m_host->width() - 32, 380));
		adjustSize();
		move(m_host->rect().center() - rect().center());
	}
	bool eventFilter(QObject *object, QEvent *event) override {
		if (object == m_host && event->type() == QEvent::Resize)
			position();
		if (object == parentWidget() && event->type() == QEvent::MouseButtonPress
			&& !geometry().contains(static_cast< QMouseEvent * >(event)->position().toPoint())) {
			reject();
			return true;
		}
		return QDialog::eventFilter(object, event);
	}
	QWidget *m_host;
};
