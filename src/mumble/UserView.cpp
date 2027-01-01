// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "UserView.h"

#include "Channel.h"
#include "ClientUser.h"
#include "Log.h"
#include "MainWindow.h"
#include "ProfileCard.h"
#include "../ServerAvatar.h"
#include "ServerHandler.h"
#include "SkinColors.h"
#include "UserModel.h"
#include "VolumeSliderWidgetAction.h"
#include "Global.h"

#include <QPainterPath>
#include <QToolTip>
#include <QtGui/QDesktopServices>
#include <QtGui/QHelpEvent>
#include <QtGui/QPainter>
#include <QtWidgets/QWhatsThis>

namespace {
constexpr int serverButtonWidth   = 28;
constexpr int serverControlsWidth = 2 * serverButtonWidth;
QRect leaveButton(const QRect &row) {
	return QRect(row.right() + 1 - serverButtonWidth, row.bottom() + 1 - qMin(58, row.height()), serverButtonWidth,
				 qMin(58, row.height()));
}
QRect infoButton(const QRect &row) {
	return leaveButton(row).translated(-serverButtonWidth, 0);
}
} // namespace

bool ProfileCard::display(QWidget *source, const QModelIndex &index, ClientUser *user, QPoint global, bool clicked) {
	if (!user || !index.isValid())
		return false;
	static QPointer< ProfileCard > active;
	if (active && active->isVisible()) {
		if (!clicked && (active->pinned || (active->identity == index && active->hoverRow.contains(global))))
			return true;
		active->close();
	}
	auto *window     = Global::get().mw;
	const bool self  = user->uiSession == Global::get().uiSession;
	const auto bytes = user->property("profileBanner").toByteArray();
	QPixmap cover;
	if (ServerAvatar::validProfileBanner(bytes))
		cover.loadFromData(bytes, "PNG");
	auto *card = new ProfileCard(source->window(), user->qsName, window->pmModel->avatarFor(user, false).pixmap(152, 152),
								 cover, self ? MainWindow::tr("Edit profile") : MainWindow::tr("Message"));
	active     = card;
	card->identity = index;
	auto refresh = [card, user] {
		QStringList lines;
		if (user->cameraStream)
			lines << UserModel::tr("Camera live");
		if (user->displayStream)
			lines << UserModel::tr("Screen sharing");
		const auto description = card->identity.data(BioRole).toString();
		if (!description.isEmpty())
			lines << description;
		card->setBio(lines.join(QStringLiteral(" · ")));
	};
	refresh();
	connect(window->pmModel, &UserModel::commentReceived, card, [user, refresh](ClientUser *updated) {
		if (updated == user && !updated->qsComment.isEmpty())
			refresh();
	});
	connect(user, &QObject::destroyed, card, &QWidget::close);
	connect(card->button, &QPushButton::clicked, card, [window, card, self, target = QPointer< ClientUser >(user)] {
		card->close();
		if (!target)
			return;
		if (self)
			window->editProfile();
		else
			window->openTextMessageDialog(target);
	});
	QRect row;
	if (!clicked) {
		if (auto *view = qobject_cast< QAbstractItemView * >(source->parentWidget()))
			row = view->visualRect(index).translated(source->mapToGlobal(QPoint()));
		else
			row = QRect(source->mapToGlobal(QPoint()), source->size());
	}
	card->present(global, clicked, row);
	return true;
}

UserDelegate::UserDelegate(QObject *p) : QStyledItemDelegate(p) {
}

void UserDelegate::adjustIcons(int iconTotalDimension, int iconIconPadding, int iconIconDimension) {
	m_iconTotalDimension = iconTotalDimension;
	m_iconIconPadding    = iconIconPadding;
	m_iconIconDimension  = iconIconDimension;
}

QSize UserDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const {
	QSize size = QStyledItemDelegate::sizeHint(option, index);
	if (!Global::get().s.bMinimalView) {
		const bool server = index.data(UserModel::ServerRole).isValid();
		size.setHeight(qMax(server ? 58 : 40, size.height() + 6));
		if (server)
			size.rwidth() += serverControlsWidth;
		if (server && Global::get().sh && !Global::get().sh->serverBanner.isNull())
			size.rheight() += 86;
		size.rwidth() += 34;
	}
	return size;
}

void UserDelegate::paint(QPainter *painter, const QStyleOptionViewItem &row, const QModelIndex &index) const {
	auto option = row;
	if (row.rect.height() >= 144 && index.data(UserModel::ServerRole).isValid() && Global::get().sh
		&& !Global::get().sh->serverBanner.isNull()) {
		QRect strip = row.rect;
		strip.setHeight(86);
		const auto &image = Global::get().sh->serverBanner;
		QRect target(QPoint(), image.size().scaled(strip.size(), Qt::KeepAspectRatioByExpanding));
		target.moveCenter(strip.center());
		painter->save();
		painter->setClipRect(strip, Qt::IntersectClip);
		painter->setRenderHint(QPainter::SmoothPixmapTransform);
		painter->drawPixmap(target, image);
		painter->restore();
		option.rect.setTop(strip.bottom() + 1);
	}
	const QAbstractItemModel *m = index.model();
	const QModelIndex idxc1     = index.sibling(index.row(), 1);
	QVariant data               = m->data(idxc1);
	QList< QVariant > ql        = data.toList();

	// Allow a UserView's BackgroundRole to override the current theme's default color.
	QVariant bg = index.data(Qt::BackgroundRole);
	if (bg.isValid()) {
		painter->fillRect(option.rect, bg.value< QBrush >());
	}

	painter->save();

	if (auto *model = qobject_cast< const UserModel * >(m)) {
		if (auto *user = model->getUser(index)) {
			const auto progress = user->property("moveProgress");
			if (progress.isValid()) {
				painter->setClipRect(option.rect, Qt::IntersectClip);
				painter->translate(-10. * (1. - progress.toReal()), 0.);
				painter->setOpacity(.45 + .55 * progress.toReal());
			}
		}
	}
	QStyleOptionViewItem o = option;
	initStyleOption(&o, index);

	QStyle *style        = o.widget->style();
	QIcon::Mode iconMode = QIcon::Normal;

	QPalette::ColorRole colorRole = ((o.state & QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text);
#if defined(Q_OS_WIN)
	// Qt's Vista Style has the wrong highlight color for treeview items
	// We can't check for QStyleSheetStyle so we have to search the children list search for a QWindowsVistaStyle
	QList< QObject * > hierarchy = style->findChildren< QObject * >();
	hierarchy.insert(0, style);
	for (QObject *obj : hierarchy) {
		if (QString::fromUtf8(obj->metaObject()->className()) == QString::fromUtf8("QWindowsVistaStyle")) {
			colorRole = QPalette::Text;
			break;
		}
	}
#endif

	// draw background
	const bool sidebar = Global::get().s.bSidebarLayout && !Global::get().s.bMinimalView;
	painter->save();
	if (sidebar) {
		// The viewport overlay already animates the hover. Avoid a second instant QSS highlight.
		o.state &= ~QStyle::State_MouseOver;
		painter->setRenderHint(QPainter::Antialiasing);
		QPainterPath rowClip;
		rowClip.addRoundedRect(QRectF(o.rect.adjusted(1, 2, -4, -2)), 9, 9);
		painter->setClipPath(rowClip, Qt::IntersectClip);
	}
	style->drawPrimitive(QStyle::PE_PanelItemViewItem, &o, painter, o.widget);
	painter->restore();

	// resize rect to exclude the icons
	o.rect = option.rect.adjusted(0, 0, static_cast< int >(-m_iconTotalDimension * ql.count()), 0);

	const QVariant server = index.data(UserModel::ServerRole);
	QVariant avatar       = Global::get().s.bMinimalView ? QVariant() : index.data(UserModel::AvatarRole);
	if (server.isValid()) {
		o.text = server.toString();
		o.font.setBold(true);
		o.font.setPointSizeF(o.font.pointSizeF() > 0 ? o.font.pointSizeF() + 1 : 11);
		o.fontMetrics = QFontMetrics(o.font);
		avatar        = QVariant::fromValue((Global::get().sh && !Global::get().sh->serverAvatar.isNull()
												 ? Global::get().sh->serverAvatar
												 : SkinColors::serverBadge(o.text)));
		QIcon(QLatin1String("skin:Information_icon.svg"))
			.paint(painter,
				   QStyle::alignedRect(option.direction, Qt::AlignCenter, QSize(20, 20), infoButton(option.rect)));
		QIcon(QLatin1String("skin:disconnect.svg"))
			.paint(painter,
				   QStyle::alignedRect(option.direction, Qt::AlignCenter, QSize(20, 20), leaveButton(option.rect)));
		o.rect.adjust(0, 0, -serverControlsWidth, 0);
	}
	if (avatar.isValid()) {
		const bool large = server.isValid() && !Global::get().s.bMinimalView;
		const int side   = large ? 40 : (sidebar ? 30 : 28);
		const QRect square(o.rect.left() + (large ? 8 : 2), o.rect.top() + (o.rect.height() - side) / 2, side, side);
		avatar.value< QIcon >().paint(painter, square);
		o.rect.adjust(large ? 56 : (sidebar ? 40 : 34), 0, 0, 0);
		o.features.setFlag(QStyleOptionViewItem::HasDecoration, false);
		o.icon = QIcon();
	} else {
		const QRect decorationRect = style->subElementRect(QStyle::SE_ItemViewItemDecoration, &o, o.widget);
		o.icon.paint(painter, decorationRect, o.decorationAlignment, iconMode, QIcon::On);
	}

	// draw text
	QRect textRect   = style->subElementRect(QStyle::SE_ItemViewItemText, &o, o.widget);
	QString itemText = o.fontMetrics.elidedText(o.text, o.textElideMode, textRect.width());
	painter->setFont(o.font);
	style->drawItemText(painter, textRect, static_cast< int >(o.displayAlignment), o.palette, true, itemText,
						colorRole);

	// draw icons to original rect
	const QRect ps     = QRect(option.rect.right() - (server.isValid() ? serverControlsWidth : 0)
								   - (static_cast< int >(ql.size() * m_iconTotalDimension)),
							   option.rect.y(), static_cast< int >(ql.size() * m_iconTotalDimension), option.rect.height());
	const int iconPosY = (option.rect.height() / 2) - (m_iconIconDimension / 2);

	for (int i = 0; i < ql.size(); ++i) {
		QRect r = ps;
		r.setSize(QSize(m_iconIconDimension, m_iconIconDimension));
		r.translate(i * m_iconTotalDimension + m_iconIconPadding, iconPosY);
		QRect p = QStyle::alignedRect(option.direction, option.decorationAlignment, r.size(), r);
		qvariant_cast< QIcon >(ql[i]).paint(painter, p, option.decorationAlignment, iconMode, QIcon::On);
	}

	painter->restore();
}

bool UserDelegate::helpEvent(QHelpEvent *evt, QAbstractItemView *view, const QStyleOptionViewItem &option,
							 const QModelIndex &index) {
	if (index.isValid()) {
		const QAbstractItemModel *m      = index.model();
		const QModelIndex firstColumnIdx = index.sibling(index.row(), 1);
		QVariant data                    = m->data(firstColumnIdx);
		QList< QVariant > iconList       = data.toList();
		const auto offset                = static_cast< int >(iconList.size() * -m_iconTotalDimension);
		const bool server                = index.data(UserModel::ServerRole).isValid();
		if (server && leaveButton(option.rect).contains(evt->pos())) {
			QToolTip::showText(evt->globalPos(), tr("Leave server"), view);
			return true;
		}
		if (server && infoButton(option.rect).contains(evt->pos())) {
			QToolTip::showText(evt->globalPos(), tr("Server information"), view);
			return true;
		}
		const int firstIconPos = option.rect.topRight().x() + offset - (server ? serverControlsWidth : 0);

		if (evt->pos().x() >= firstIconPos) {
			return QStyledItemDelegate::helpEvent(evt, view, option, firstColumnIdx);
		}
		if (auto *model = qobject_cast< const UserModel * >(m))
			if (ProfileCard::display(view->viewport(), index, model->getUser(index), evt->globalPos(), false))
				return true;
	}
	return QStyledItemDelegate::helpEvent(evt, view, option, index);
}

UserView::UserView(QWidget *p) : QTreeView(p), m_userDelegate(make_qt_unique< UserDelegate >(this)) {
	adjustIcons();
	setItemDelegate(m_userDelegate.get());

	// Because in Qt fonts take some time to initialize properly, we have to delay the call
	// to adjustIcons a bit in order to give the fonts the necessary time (so we can read out
	// the actual font details).
	QTimer::singleShot(0, [this]() { adjustIcons(); });

	connect(this, SIGNAL(doubleClicked(const QModelIndex &)), this, SLOT(nodeActivated(const QModelIndex &)));
}

void UserView::adjustIcons() {
	// Calculate the icon size for status icons based on font size
	// This should automaticially adjust size when the user has
	// display scaling enabled
	m_iconTotalDimension = qMax(Global::get().s.bMinimalView ? 0 : 22, QFontMetrics(font()).height());
	int iconIconPadding   = 1;
	int iconIconDimension = m_iconTotalDimension - (2 * iconIconPadding);
	m_userDelegate->adjustIcons(m_iconTotalDimension, iconIconPadding, iconIconDimension);
	viewport()->update();
}

/**
 * This implementation contains a special handler to display
 * custom what's this entries for items. All other events are
 * passed on.
 */
bool UserView::event(QEvent *evt) {
	if (evt->type() == QEvent::WhatsThisClicked) {
		QWhatsThisClickedEvent *qwtce = static_cast< QWhatsThisClickedEvent * >(evt);
		QDesktopServices::openUrl(qwtce->href());
		evt->accept();
		return true;
	}
	return QTreeView::event(evt);
}

/**
 * This function is used to create custom behaviour when clicking
 * on user/channel icons (e.Global::get(). showing the comment)
 */
void UserView::mousePressEvent(QMouseEvent *evt) {
	const auto index = indexAt(evt->pos());
	m_leavePressed   = evt->button() == Qt::LeftButton && index.data(UserModel::ServerRole).isValid()
					 && leaveButton(visualRect(index)).contains(evt->pos());
	if (!m_leavePressed)
		QTreeView::mousePressEvent(evt);
}

void UserView::mouseReleaseEvent(QMouseEvent *evt) {
	if (m_leavePressed) {
		m_leavePressed   = false;
		const auto index = indexAt(evt->pos());
		if (evt->button() == Qt::LeftButton && index.data(UserModel::ServerRole).isValid()
			&& leaveButton(visualRect(index)).contains(evt->pos()))
			Global::get().mw->qaServerDisconnect->trigger();
		return;
	}
	QPoint clickPosition = evt->pos();

	QModelIndex idx = indexAt(clickPosition);
	if ((evt->button() == Qt::LeftButton) && idx.isValid()) {
		UserModel *userModel         = qobject_cast< UserModel * >(model());
		ClientUser *clientUser = userModel->getUser(idx);
		const Channel *channel       = userModel->getChannel(idx);

		// This is the x offset of the _beginning_ of the comment icon starting from the
		// right.
		// Thus if the comment icon is the last icon that is displayed, this is equal to
		// the negative width of a icon's width (which it is initialized to here). For
		// every icon that is displayed to the right of the comment icon, we have to subtract
		// m_iconTotalDimension once.
		const bool server = idx.data(UserModel::ServerRole).isValid();
		if (server && infoButton(visualRect(idx)).contains(clickPosition)) {
			Global::get().mw->qaServerInformation->trigger();
			return;
		}
		if (!Global::get().s.bMinimalView && clientUser
			&& visualRect(idx).adjusted(0, 0, 34 - visualRect(idx).width(), 0).contains(clickPosition))
			ProfileCard::display(viewport(), idx, clientUser, evt->globalPosition().toPoint(), true);
		int commentIconPxOffset = -m_iconTotalDimension - (server ? serverControlsWidth : 0);
		bool hasComment         = false;

		if (Global::get().s.bMinimalView && clientUser && !clientUser->qbaCommentHash.isEmpty()) {
			hasComment = true;

			if (clientUser->bLocalIgnore)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bRecording)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bPrioritySpeaker)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bMute)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bSuppress)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bSelfMute)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bLocalMute)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bSelfDeaf)
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->bDeaf)
				commentIconPxOffset -= m_iconTotalDimension;
			if (!clientUser->qsFriendName.isEmpty())
				commentIconPxOffset -= m_iconTotalDimension;
			if (clientUser->iId >= 0)
				commentIconPxOffset -= m_iconTotalDimension;

		} else if (channel && !channel->qbaDescHash.isEmpty()) {
			hasComment = true;

			switch (channel->m_filterMode) {
				case ChannelFilterMode::PIN:
				case ChannelFilterMode::HIDE:
					commentIconPxOffset -= m_iconTotalDimension;
					break;
				case ChannelFilterMode::NORMAL:
					// NOOP
					break;
			}

			if (channel->hasEnterRestrictions) {
				commentIconPxOffset -= m_iconTotalDimension;
			}
		}

		if (hasComment) {
			QRect r                    = visualRect(idx);
			const int commentIconPxPos = r.topRight().x() + commentIconPxOffset;

			if ((clickPosition.x() >= commentIconPxPos)
				&& (clickPosition.x() <= (commentIconPxPos + m_iconTotalDimension))) {
				// Clicked comment icon
				QString str = userModel->data(idx, UserModel::CommentRole).toString();
				if (str.isEmpty()) {
					userModel->bClicked = true;
				} else {
					QWhatsThis::showText(viewport()->mapToGlobal(r.bottomRight()), str, this);
					userModel->seenComment(idx);
				}
				return;
			}
		}
	}
	QTreeView::mouseReleaseEvent(evt);
}

void UserView::keyPressEvent(QKeyEvent *ev) {
	if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)
		UserView::nodeActivated(currentIndex());
	QTreeView::keyPressEvent(ev);
}

void UserView::wheelEvent(QWheelEvent *event) {
	if (!VolumeSliderWidgetAction::handleMouseWheel(*event)) {
		return QTreeView::wheelEvent(event);
	}
}

void UserView::nodeActivated(const QModelIndex &idx) {
	UserModel *um = static_cast< UserModel * >(model());
	ClientUser *p = um->getUser(idx);
	if (p) {
		Global::get().mw->openTextMessageDialog(p);
		return;
	}

	Channel *c = um->getChannel(idx);
	if (c) {
		// if a channel is activated join it
		Global::get().sh->joinChannel(Global::get().uiSession, c->iId);
	}
}

void UserView::keyboardSearch(const QString &) {
	// Disable keyboard search for the UserView in order to prevent jumping wildly through the
	// UI just because the user has accidentally typed something on their keyboard.
	return;
}

void UserView::updateChannel(const QModelIndex &idx) {
	UserModel *um = static_cast< UserModel * >(model());

	if (!idx.isValid()) {
		return;
	}

	Channel *c = um->getChannel(idx);

	for (int i = 0; idx.model()->index(i, 0, idx).isValid(); ++i) {
		updateChannel(idx.model()->index(i, 0, idx));
	}

	if (c && idx.parent().isValid()) {
		setRowHidden(idx.row(), idx.parent(), c->isFiltered());
	}
}

void UserView::dataChanged(const QModelIndex &topLeft, const QModelIndex &bottomRight, const QVector< int > &) {
	UserModel *um = static_cast< UserModel * >(model());
	int nRowCount = um->rowCount();
	int i;
	for (i = 0; i < nRowCount; i++)
		updateChannel(um->index(i, 0));

	QTreeView::dataChanged(topLeft, bottomRight);
}
