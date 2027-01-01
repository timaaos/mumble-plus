// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_AVATAR_H_
#define MUMBLE_MUMBLE_AVATAR_H_

#include <QBuffer>
#include <QCoreApplication>
#include <QIcon>
#include <QImageReader>
#include <QTimer>

// The timer only schedules repaints. Decoding resumes on demand when a visible
// row or the profile strip asks for another frame.
class Avatar : public QTimer {
	Q_DECLARE_TR_FUNCTIONS(Avatar)
public:
	static constexpr int Side      = 256;
	static constexpr int MaxBytes  = 256 * 1024;
	static constexpr int MaxFrames = 60;
	static constexpr int MinDelay  = 80;

	explicit Avatar(QByteArray data);
	QIcon frame(bool speaking);
	static QIcon displayIcon(const QIcon &picture, const QColor &activity = QColor());
	static QByteArray format(const QByteArray &data);
	static QByteArray editBanner(QWidget *parent, const QString &path);
	static QByteArray editBanner(QWidget *parent, const QImage &photo);
	static QByteArray editImage(QWidget *parent, QByteArray source, unsigned int serverLimit);
	static QByteArray edit(QWidget *parent, const QString &path, unsigned int serverLimit);
	static QByteArray encode(QByteArray source, const QRect &crop, int limit);

private:
	QBuffer m_buffer;
	QImageReader m_reader;
	QIcon m_first;
	QIcon m_current;
	int m_frameCount = 1;
	int m_delay      = 0;
	int m_remaining  = 0;
	int m_position   = 0;
	void rewind();
};
#endif
