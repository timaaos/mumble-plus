// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include "ChannelSidebar.h"
#include "ServerProfile.h"
#include "SkinColors.h"
#include <QCache>
#include <QGridLayout>
#include <QPushButton>

#include <QFrame>
#include <QLabel>
#include <QVBoxLayout>

class ServerDetails : public QFrame {
public:
	ServerDetails(QWidget *parent, QVBoxLayout *list, QPushButton *add) : QFrame(parent), m_list(list), m_add(add) {
		setFrameShape(QFrame::StyledPanel);
		setObjectName(QStringLiteral("serverDetails"));
		setStyleSheet(QStringLiteral("QFrame#serverDetails { background: palette(base); border: none; "
									 "border-top-left-radius: 10px; border-top-right-radius: 10px; }"));
		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(20, 24, 20, 20);
		layout->setSpacing(10);
		m_badge = new QLabel(this);
		layout->addWidget(m_badge);
		m_name = new QLabel(this);
		m_name->setWordWrap(true);
		m_name->setTextFormat(Qt::PlainText);
		m_name->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold;"));
		layout->addWidget(m_name);
		m_address = new QLabel(this);
		m_address->setTextFormat(Qt::PlainText);
		m_address->setTextInteractionFlags(Qt::TextSelectableByMouse);
		m_address->setWordWrap(true);
		layout->addWidget(m_address);
		m_description = new QLabel(this);
		m_description->setTextFormat(Qt::PlainText);
		m_description->setWordWrap(true);
		layout->addWidget(m_description);
		layout->addSpacing(10);
		m_info = new QLabel(this);
		m_info->setWordWrap(true);
		m_info->setTextFormat(Qt::PlainText);
		layout->addWidget(m_info);
		layout->addStretch();
	}

	ChannelSidebar *profileBar   = nullptr;
	QToolButton *more            = nullptr;
	QWidget *actions             = nullptr;
	QPushButton *connectButton   = nullptr;
	QPushButton *directoryAction = nullptr;

	void fitWidth(int width, QGridLayout *grid) {
		const bool wide        = width >= ChannelSidebar::CompactWidth;
		const int sidebarWidth = qBound(260, parentWidget()->width() - 340, 306);
		m_add->setText(width - (wide ? sidebarWidth + 10 : 0) < 360 ? QStringLiteral("+")
																	: QStringLiteral("+  ") + m_add->toolTip());
		if (wide) {
			setFixedWidth(sidebarWidth);
		}
		if (profileBar && (wide != m_wide || grid->indexOf(profileBar) < 0)) {
			grid->removeWidget(profileBar);
			profileBar->setProfileAtTop(!wide);
			if (wide)
				grid->addWidget(profileBar, 5, 0);
			else
				grid->addWidget(profileBar, 0, 1, 1, 2);
		}
		if (wide != m_wide) {
			if (wide) {
				m_list->removeWidget(actions);
				actions->setStyleSheet(QStringLiteral("QWidget#serverActions { background: palette(base); }"));
				actions->layout()->setContentsMargins(10, 6, 10, 6);
				grid->addWidget(actions, 4, 0);
			} else {
				grid->removeWidget(actions);
				actions->setStyleSheet(QString());
				actions->layout()->setContentsMargins(0, 0, 0, 0);
				m_list->addWidget(actions);
			}
			m_wide = wide;
		}
		auto *buttons = static_cast< QBoxLayout * >(actions->layout());
		int required  = buttons->spacing() + 24;
		for (int i = 0; i < buttons->count(); ++i) {
			required += buttons->itemAt(i)->sizeHint().width();
		}
		buttons->setDirection(wide || width < required ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
		setVisible(wide);
	}

	ServerProfile profile(Database &db, const QString &host, unsigned short port) {
		const auto id = ServerProfile::key(host, port);
		if (auto *cached = m_profiles.object(id)) {
			return *cached;
		}
		const auto result = ServerProfile::load(db, id);
		m_profiles.insert(id, new ServerProfile(result));
		return result;
	}

	void display(const QString &name, const QString &address, const QString &info, const ServerProfile &saved = {}) {
		const auto badge = saved.avatar.isNull() ? SkinColors::serverBadge(name) : saved.avatar;
		m_badge->setPixmap(badge.pixmap(64, 64));
		m_name->setText(name);
		m_description->setVisible(!saved.description.isEmpty());
		m_description->setText(saved.description.size() > 220 ? saved.description.left(219) + QChar(0x2026)
															  : saved.description);
		m_address->setText(address);
		m_address->setVisible(!address.isEmpty());
		m_info->setText(info);
	}

private:
	QVBoxLayout *m_list;
	QPushButton *m_add;
	bool m_wide = false;
	QCache< QByteArray, ServerProfile > m_profiles{ 64 };
	QLabel *m_description;
	QLabel *m_badge;
	QLabel *m_name;
	QLabel *m_address;
	QLabel *m_info;
};
