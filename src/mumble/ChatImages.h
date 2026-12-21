// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#pragma once

#include <QAbstractTextDocumentLayout>
#include <QImage>
#include <QPixmap>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QUrl>

namespace ChatImages {
// Only use images held by the log document. Never fetch a linked resource.
inline QImage image(QTextDocument &document, const QString &name) {
	const QUrl url(name);
	if (!url.isValid() || url.scheme() != QLatin1String("data"))
		return {};
	const auto resource = document.resource(QTextDocument::ImageResource, url);
	if (resource.metaType().id() == QMetaType::QPixmap)
		return resource.value< QPixmap >().toImage();
	return resource.value< QImage >();
}

inline void constrain(QTextDocument &document) {
	// Collect ranges first. Applying a format can invalidate block iterators.
	struct Change {
		int start, length;
		QTextImageFormat format;
	};
	QList< Change > changes;
	for (auto block = document.begin(); block.isValid(); block = block.next()) {
		for (auto it = block.begin(); !it.atEnd(); ++it) {
			const auto fragment = it.fragment();
			if (!fragment.charFormat().isImageFormat())
				continue;
			auto format     = fragment.charFormat().toImageFormat();
			const auto size = image(document, format.name()).size();
			if (size.isEmpty())
				continue;
			const QSize bounds(300, 180);
			const auto width  = format.width() > 0 ? format.width() : size.width();
			const auto height = format.height() > 0 ? format.height() : size.height();
			if (width <= bounds.width() && height <= bounds.height())
				continue;
			const auto scaled = size.scaled(bounds, Qt::KeepAspectRatio);
			format.setWidth(qMax(1, scaled.width()));
			format.setHeight(qMax(1, scaled.height()));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
			format.setMaximumWidth(QTextLength(QTextLength::PercentageLength, 95));
#endif
			changes.append({ fragment.position(), fragment.length(), format });
		}
	}
	QTextCursor cursor(&document);
	for (const auto &change : changes) {
		cursor.setPosition(change.start);
		cursor.setPosition(change.start + change.length, QTextCursor::KeepAnchor);
		cursor.setCharFormat(change.format);
	}
}
} // namespace ChatImages
