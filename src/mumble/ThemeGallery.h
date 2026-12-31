// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_THEMEGALLERY_H_
#define MUMBLE_MUMBLE_THEMEGALLERY_H_

#include <QListWidget>
#include <QResizeEvent>

class ThemeGallery : public QListWidget {
public:
	explicit ThemeGallery(QWidget *parent = nullptr) : QListWidget(parent) {
		setViewMode(QListView::IconMode);
		setFlow(QListView::LeftToRight);
		setWrapping(true);
		setMovement(QListView::Static);
		setResizeMode(QListView::Adjust);
		setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
		setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		setWordWrap(true);
		setFixedHeight(2 * (108 + 2 * fontMetrics().height()) + 8);
	}

	bool filter(const QString &query) {
		const auto text = query.trimmed();
		bool found = false;
		for (int i = 0; i < count(); ++i) {
			const bool match = item(i)->text().contains(text, Qt::CaseInsensitive);
			item(i)->setHidden(!match);
			found |= match;
		}
		if (currentItem() && !currentItem()->isHidden())
			scrollToItem(currentItem(), PositionAtCenter);
		else
			scrollToTop();
		return found;
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		const int available = qMax(1, viewport()->width());
		const int columns = qMax(1, available / 150);
		const int cell = qMax(1, (available - 4) / columns);
		const int image = qBound(1, cell - 18, 162);
		setIconSize(QSize(image, image * 11 / 18));
		setGridSize(QSize(cell, iconSize().height() + 10 + 2 * fontMetrics().height()));
		QListWidget::resizeEvent(event);
	}
};

#endif
