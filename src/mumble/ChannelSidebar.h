// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_CHANNELSIDEBAR_H_
#define MUMBLE_MUMBLE_CHANNELSIDEBAR_H_

#include <QAction>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWidget>

class ChannelSidebar : public QWidget {
	Q_OBJECT
public:
	ChannelSidebar(QTreeView &users, QAction &mute, QAction &deafen, QAction &settings, QWidget *parent = nullptr);
	ChannelSidebar(QTreeView *users, QAction &mute, QAction &deafen, QAction &settings, QWidget *parent);
	void setUser(const QString &name, const QString &status);
	void setProfileAtTop(bool top);
	QToolButton *addSharingButton();
	void setSidebarLayout(bool enabled, bool minimal);

	QRect profileRect() const { return QRect(mapToGlobal(m_panel.pos()), m_panel.size()); }
	bool profileAtTop() const { return m_profileAtTop; }
	int profileHeight() const { return qMax(m_panel.minimumHeight(), m_panel.sizeHint().height()); }
	void setAvatar(const QIcon &icon);

	// Reserve the overhang in the tree viewport so the last row remains accessible.
	static constexpr int CompactWidth = 600;
	static constexpr int AvatarOverhang   = 18;
	static constexpr int CornerRadius = 12;
	static constexpr int ProfileClearance = AvatarOverhang + 4 + CornerRadius;

protected:
	bool eventFilter(QObject *object, QEvent *event) override;

signals:
	void editProfileRequested();

private:
	void updateViewportMask();
	QPointer< QWidget > m_viewport;
	bool m_rounded      = false;
	bool m_profileAtTop = false;
	QWidget m_panel;
	QWidget m_edge;
	QToolButton m_avatar;
	QLabel m_name;
	QLabel m_status;
	QToolButton m_mute;
	QToolButton m_deafen;
	QToolButton m_settings;
	QHBoxLayout m_controls;
	QVBoxLayout m_labels;
	QVBoxLayout m_layout;
};

#endif // MUMBLE_MUMBLE_CHANNELSIDEBAR_H_
