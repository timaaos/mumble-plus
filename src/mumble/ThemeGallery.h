// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_THEMEGALLERY_H_
#define MUMBLE_MUMBLE_THEMEGALLERY_H_

#include <QListWidget>
#include <QScrollBar>
#include <QWheelEvent>

class ThemeGallery : public QListWidget {
public:
	explicit ThemeGallery(QWidget *parent = nullptr) : QListWidget(parent) {
		setViewMode(QListView::IconMode);
		setFlow(QListView::LeftToRight);
		setWrapping(false);
		setMovement(QListView::Static);
		setResizeMode(QListView::Adjust);
		setIconSize(QSize(136, 83));
		setGridSize(QSize(166, 96 + 2 * fontMetrics().height()));
		setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
		setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
		setWordWrap(true);
		setFixedHeight(gridSize().height() + horizontalScrollBar()->sizeHint().height() + 8);
	}

protected:
	void wheelEvent(QWheelEvent *event) override {
		const int delta =
			event->pixelDelta().y() ? event->pixelDelta().y() : event->angleDelta().y() * gridSize().width() / 120;
		if (delta && !event->angleDelta().x() && horizontalScrollBar()->maximum() > 0) {
			auto *bar = horizontalScrollBar();
			bar->setValue(bar->value() - delta);
			event->accept();
			return;
		}
		QListWidget::wheelEvent(event);
	}
};

#endif
