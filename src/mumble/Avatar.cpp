// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "Avatar.h"
#include "../ServerAvatar.h"
#include "EditorPanel.h"
#include "SkinColors.h"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QHash>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmapCache>
#include <QPushButton>
#include <QSlider>
#include <QVBoxLayout>
#include <gif_lib.h>
#include <memory>

QByteArray Avatar::format(const QByteArray &data) {
	if (data.startsWith("GIF89a") || data.startsWith("GIF87a")) {
		return "gif";
	}
	return data.startsWith("\x89PNG\r\n\x1a\n") ? QByteArray("png") : QByteArray();
}

static QIcon thumbnail(const QImage &image) {
	return QIcon(QPixmap::fromImage(image.scaled(128, 128, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)));
}

QIcon Avatar::displayIcon(const QIcon &picture, const QColor &activity) {
	const QColor color = activity.isValid() ? activity : SkinColors::idle;
	const QString key  = QStringLiteral("MumbleAvatar/%1/%2/%3/%4")
							.arg(picture.cacheKey())
							.arg(color.rgba())
							.arg(SkinColors::foreground.rgba())
							.arg(activity.isValid());
	QPixmap tile;
	if (QPixmapCache::find(key, &tile)) {
		return QIcon(tile);
	}
	tile = QPixmap(128, 128);
	tile.fill(Qt::transparent);
	QPainter painter(&tile);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	painter.setPen(Qt::NoPen);
	const QRectF bounds(0, 0, 128, 128);
	constexpr int radius = 12;
	if (picture.isNull()) {
		painter.setBrush(color);
		painter.drawRoundedRect(bounds, radius, radius);
		const QColor glyph = activity.isValid() ? (qGray(color.rgb()) > 145 ? Qt::black : Qt::white)
												: SkinColors::foreground;
		painter.fillRect(44, 24, 40, 40, glyph);
		painter.fillRect(26, 74, 76, 32, glyph);
	} else {
		QPixmap source = picture.pixmap(128, 128);
		source.setDevicePixelRatio(1);
		if (source.size() != tile.size()) {
			source = source.scaled(tile.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		}
		painter.setBrush(QBrush(source));
		painter.drawRoundedRect(bounds, radius, radius);
		if (activity.isValid()) {
			painter.setBrush(Qt::NoBrush);
			painter.setPen(QPen(activity, 10));
			painter.drawRoundedRect(bounds.adjusted(5, 5, -5, -5), radius - 5, radius - 3.5);
		}
	}
	painter.end();
	QPixmapCache::insert(key, tile);
	return QIcon(tile);
}

Avatar::Avatar(QByteArray data) {
	setSingleShot(true);
	if (data.isEmpty() || data.size() > MaxBytes || format(data).isEmpty()) {
		return;
	}
	QBuffer input(&data);
	input.open(QIODevice::ReadOnly);
	QImageReader reader(&input, format(data));
	reader.setAutoDetectImageFormat(false);
	if (reader.size() != QSize(Side, Side)) {
		return;
	}
	const QImage first = reader.read();
	if (first.size() != QSize(Side, Side)) {
		return;
	}
	m_first         = thumbnail(first);
	const int count = format(data) == "gif" ? reader.imageCount() : 1;
	if (count > 1 && count <= MaxFrames) {
		m_frameCount = count;
		m_delay      = reader.nextImageDelay();
		m_buffer.setData(data);
		m_buffer.open(QIODevice::ReadOnly);
	}
}

void Avatar::rewind() {
	m_buffer.seek(0);
	m_reader.setDevice(&m_buffer);
	m_reader.setAutoDetectImageFormat(false);
	m_reader.setFormat(format(m_buffer.data()));
	m_position = 0;
}

QIcon Avatar::frame(bool speaking) {
	if (m_frameCount <= 1)
		return m_first;
	if (!speaking) {
		if (isActive()) {
			m_remaining = qMax(1, remainingTime());
			stop();
		}
		return m_current.isNull() ? m_first : m_current;
	}
	if (m_remaining > 0) {
		start(m_remaining);
		m_remaining = 0;
	}
	if (isActive()) {
		return m_current;
	}
	if (m_current.isNull() || m_position == m_frameCount) {
		rewind();
		m_current = m_first;
		start(qBound(MinDelay, m_delay, 10000));
		return m_current;
	}
	if (m_position == 0) {
		// The GIF decoder needs frame one to composite subsequent frames.
		m_reader.read();
		++m_position;
	}
	const QImage next = m_reader.read();
	if (next.size() != QSize(Side, Side)) {
		m_frameCount = 1;
		m_reader.setDevice(nullptr);
		return m_first;
	}
	m_current = thumbnail(next);
	++m_position;
	start(qBound(MinDelay, m_reader.nextImageDelay(), 10000));
	return m_current;
}

namespace {
class CropPreview : public QWidget {
public:
	explicit CropPreview(const QImage &image, int aspect = 1) : m_image(image), m_aspect(aspect) {
		setFixedSize(aspect == 1 ? QSize(Avatar::Side, Avatar::Side) : QSize(300, 100));
		setCursor(Qt::OpenHandCursor);
		setZoom(100);
	}
	void setFrame(const QImage &frame) {
		m_image = frame;
		update();
	}
	QRect crop;
	void setZoom(int zoom) {
		const int side      = qMax(1, qMin(m_image.width() / m_aspect, m_image.height()) * 100 / zoom);
		const QPoint center = crop.isEmpty() ? m_image.rect().center() : crop.center();
		crop.setSize(QSize(side * m_aspect, side));
		crop.moveCenter(center);
		moveCrop(crop.topLeft());
	}

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter painter(this);
		painter.fillRect(rect(), palette().base());
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.drawImage(rect(), m_image, crop);
	}
	void mousePressEvent(QMouseEvent *event) override {
		m_start  = event->position();
		m_origin = crop.topLeft();
		setCursor(Qt::ClosedHandCursor);
	}
	void mouseMoveEvent(QMouseEvent *event) override {
		if (event->buttons() & Qt::LeftButton) {
			moveCrop(m_origin + ((m_start - event->position()) * crop.width() / width()).toPoint());
		}
	}
	void mouseReleaseEvent(QMouseEvent *) override { setCursor(Qt::OpenHandCursor); }

private:
	QImage m_image;
	int m_aspect;
	QPointF m_start;
	QPoint m_origin;
	void moveCrop(QPoint position) {
		crop.moveTo(qBound(0, position.x(), m_image.width() - crop.width()),
					qBound(0, position.y(), m_image.height() - crop.height()));
		update();
	}
};

int writeGif(GifFileType *file, const GifByteType *bytes, int length) {
	auto &out = *static_cast< QByteArray * >(file->UserData);
	if (out.size() + length > Avatar::MaxBytes) {
		return 0;
	}
	out.append(reinterpret_cast< const char * >(bytes), length);
	return length;
}

bool writeFrame(GifFileType *file, const QImage &image, int delay, const QImage &previous, bool keep) {
	// Index only changed pixels. Index zero leaves the previous canvas untouched.
	QImage indexed(image.size(), QImage::Format_Indexed8);
	GifColorType colors[256] = {};
	QHash< QRgb, GifByteType > palette;
	auto indexFrame = [&](bool reduce) {
		palette.clear();
		for (int y = 0; y < image.height(); ++y) {
			auto *line = indexed.scanLine(y);
			for (int x = 0; x < image.width(); ++x) {
				const QRgb pixel = image.pixel(x, y);
				if (qAlpha(pixel) < 128 || (!previous.isNull() && pixel == previous.pixel(x, y))) {
					line[x] = 0;
					continue;
				}
				// Composited frames can exceed 255 colors. Fall back to a 6x6x6 palette.
				const auto level = [](int value) { return ((value + 25) / 51) * 51; };
				const QRgb rgb   = reduce ? qRgb(level(qRed(pixel)), level(qGreen(pixel)), level(qBlue(pixel))) : pixel;
				auto index       = palette.value(rgb);
				if (!index) {
					if (palette.size() == 255) {
						return false;
					}
					index = static_cast< GifByteType >(palette.size() + 1);
					palette.insert(rgb, index);
					colors[index] = { static_cast< GifByteType >(qRed(rgb)), static_cast< GifByteType >(qGreen(rgb)),
									  static_cast< GifByteType >(qBlue(rgb)) };
				}
				line[x] = index;
			}
		}
		return true;
	};
	if (!indexFrame(false) && !indexFrame(true)) {
		return false;
	}
	int entries = 2;
	while (entries <= palette.size()) {
		entries *= 2;
	}
	std::unique_ptr< ColorMapObject, decltype(&GifFreeMapObject) > map(GifMakeMapObject(entries, colors),
																	   GifFreeMapObject);
	const int ticks             = qBound(Avatar::MinDelay, delay, 10000) / 10;
	const GifByteType control[] = { static_cast< GifByteType >(keep ? 5 : 9), static_cast< GifByteType >(ticks & 255),
									static_cast< GifByteType >(ticks >> 8), 0 };
	if (!map || EGifPutExtension(file, GRAPHICS_EXT_FUNC_CODE, 4, control) == GIF_ERROR
		|| EGifPutImageDesc(file, 0, 0, image.width(), image.height(), false, map.get()) == GIF_ERROR) {
		return false;
	}
	for (int y = 0; y < image.height(); ++y) {
		auto *line = indexed.scanLine(y);
		if (EGifPutLine(file, line, image.width()) == GIF_ERROR) {
			return false;
		}
	}
	return true;
}
} // namespace

QByteArray Avatar::encode(QByteArray source, const QRect &crop, int limit) {
	const QByteArray type = format(source);
	if (type.isEmpty() || source.size() > 8 * 1024 * 1024 || crop.isEmpty() || crop.width() != crop.height()) {
		return {};
	}
	QBuffer input(&source);
	input.open(QIODevice::ReadOnly);
	QImageReader reader(&input, type);
	reader.setAutoDetectImageFormat(false);
	const QSize size = reader.size();
	if (size.isEmpty() || size.width() > 4096 || size.height() > 4096 || !QRect(QPoint(), size).contains(crop)) {
		return {};
	}
	const int count = type == "gif" ? reader.imageCount() : 1;
	if (count < 1 || count > MaxFrames || size.width() * size.height() > 32 * 1024 * 1024 / count) {
		return {};
	}
	limit                = qMin(limit, MaxBytes);
	const bool unchanged = size == QSize(Side, Side) && crop.size() == size && source.size() <= limit;
	QByteArray output;
	auto closeGif = [](GifFileType *file) { EGifCloseFile(file, nullptr); };
	std::unique_ptr< GifFileType, decltype(closeGif) > gif(nullptr, closeGif);
	if (type == "gif" && !unchanged) {
		gif.reset(EGifOpen(&output, writeGif, nullptr));
		if (!gif) {
			return {};
		}
		EGifSetGifVersion(gif.get(), true);
		if (EGifPutScreenDesc(gif.get(), Side, Side, 8, 0, nullptr) == GIF_ERROR) {
			return {};
		}
	}
	QImage previous;
	QImage pending;
	int delay = 0;
	for (int i = 0; i < count; ++i) {
		const QImage frame = reader.read();
		if (frame.size() != size) {
			return {};
		}
		if (unchanged) {
			continue;
		}
		const QImage image = frame.copy(crop).scaled(Side, Side, Qt::IgnoreAspectRatio,
													 gif ? Qt::FastTransformation : Qt::SmoothTransformation);
		if (gif) {
			// Keep the preceding canvas unless a pixel needs to become transparent.
			// A transparent GIF index skips drawing, so clearing requires disposal first.
			if (!pending.isNull()) {
				bool keep = true;
				for (int y = 0; keep && image.hasAlphaChannel() && y < Side; ++y) {
					for (int x = 0; x < Side; ++x) {
						if (qAlpha(image.pixel(x, y)) < 128 && qAlpha(pending.pixel(x, y)) >= 128) {
							keep = false;
							break;
						}
					}
				}
				if (!writeFrame(gif.get(), pending, delay, previous, keep)) {
					return {};
				}
				previous = keep ? pending : QImage();
			}
			pending = image;
			delay   = qBound(MinDelay, reader.nextImageDelay(), 10000);
		} else {
			QBuffer buffer(&output);
			buffer.open(QIODevice::WriteOnly);
			if (!image.save(&buffer, "PNG")) {
				return {};
			}
			if (output.size() > limit) {
				buffer.close();
				output.clear();
				buffer.open(QIODevice::WriteOnly);
				if (!image.convertToFormat(QImage::Format_Indexed8).save(&buffer, "PNG")) {
					return {};
				}
			}
		}
		if (output.size() > limit) {
			return {};
		}
	}
	if (unchanged) {
		return source;
	}
	if (gif
		&& (!writeFrame(gif.get(), pending, delay, previous, false)
			|| EGifCloseFile(gif.release(), nullptr) == GIF_ERROR)) {
		return {};
	}
	return output.size() <= limit ? output : QByteArray();
}

QByteArray Avatar::edit(QWidget *parent, const QString &path, unsigned int serverLimit) {
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > 8 * 1024 * 1024) {
		QMessageBox::warning(parent, tr("Avatar"), tr("Choose a readable PNG or GIF up to 8 MiB."));
		return {};
	}
	return editImage(parent, file.read(8 * 1024 * 1024), serverLimit);
}

QByteArray Avatar::editImage(QWidget *parent, QByteArray source, unsigned int serverLimit) {
	if (source.size() > 8 * 1024 * 1024) {
		QMessageBox::warning(parent, tr("Avatar"), tr("Choose a readable PNG or GIF up to 8 MiB."));
		return {};
	}
	QBuffer buffer(&source);
	buffer.open(QIODevice::ReadOnly);
	QImageReader reader(&buffer, format(source));
	reader.setAutoDetectImageFormat(false);
	if (format(source).isEmpty() || reader.size().isEmpty() || reader.size().width() > 4096
		|| reader.size().height() > 4096 || reader.imageCount() > MaxFrames) {
		QMessageBox::warning(parent, tr("Avatar"),
							 tr("Use a PNG or GIF up to 4096 × 4096 with at most %1 frames.").arg(MaxFrames));
		return {};
	}
	const QImage first = reader.read();
	if (first.isNull()) {
		QMessageBox::warning(parent, tr("Avatar"), tr("Unable to read this picture."));
		return {};
	}
	const int limit =
		serverLimit ? static_cast< int >(qMin(serverLimit, static_cast< unsigned int >(MaxBytes))) : MaxBytes;
	QDialog dialog(parent);
	dialog.setWindowTitle(tr("Crop avatar"));
	QVBoxLayout layout(&dialog);
	QLabel instructions(tr("Drag to position your picture. Use the slider to zoom."));
	CropPreview preview(first);
	QTimer playback;
	playback.setSingleShot(true);
	const int frames = reader.imageCount();
	if (format(source) == "gif" && frames > 1 && first.width() * first.height() <= 32 * 1024 * 1024 / frames) {
		auto schedule = [&reader, &playback]() {
			playback.start(qBound(MinDelay, reader.nextImageDelay(), 10000));
		};
		connect(&playback, &QTimer::timeout, &preview, [&, schedule, position = 1]() mutable {
			if (position == frames) {
				buffer.seek(0);
				reader.setDevice(&buffer);
				reader.setFormat("gif");
				position = 0;
			}
			const auto frame = reader.read();
			if (frame.size() != first.size())
				return;
			preview.setFrame(frame);
			++position;
			schedule();
		});
		schedule();
	}
	QSlider zoom(Qt::Horizontal);
	zoom.setAccessibleName(tr("Zoom"));
	zoom.setRange(100, 400);
	zoom.setValue(100);
	connect(&zoom, &QSlider::valueChanged, &preview, &CropPreview::setZoom);
	QLabel details(tr("256 × 256  ·  %1 bytes maximum").arg(limit));
	QLabel status;
	status.setWordWrap(true);
	QDialogButtonBox buttons(QDialogButtonBox::Cancel);
	auto *upload = buttons.addButton(tr("Use picture"), QDialogButtonBox::AcceptRole);
	QByteArray result;
	connect(upload, &QPushButton::clicked, &dialog, [&]() {
		result = encode(source, preview.crop, limit);
		if (result.isEmpty()) {
			status.setText(tr("Cannot fit this picture within the limits. Try a simpler image or a shorter GIF."));
			return;
		}
		dialog.accept();
	});
	connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout.addWidget(&instructions);
	layout.addWidget(&preview, 0, Qt::AlignCenter);
	layout.addWidget(&zoom);
	layout.addWidget(&details);
	layout.addWidget(&status);
	layout.addWidget(&buttons);
	return dialog.exec() == QDialog::Accepted ? result : QByteArray();
}

QByteArray Avatar::editBanner(QWidget *parent, const QString &path) {
	QImageReader reader(path);
	reader.setAutoTransform(true);
	const auto size = reader.size();
	if (size.isEmpty() || size.width() > 8192 || size.height() > 8192 || size.width() * size.height() > 32000000)
		return {};
	return editBanner(parent, reader.read());
}

QByteArray Avatar::editBanner(QWidget *parent, const QImage &photo) {
	if (photo.width() < 3 || photo.width() > 8192 || photo.height() > 8192 || photo.sizeInBytes() > 128000000
		|| photo.width() * photo.height() > 32000000)
		return {};
	QDialog dialog(parent);
	auto *layout = new QVBoxLayout(&dialog);
	layout->setContentsMargins(20, 20, 20, 16);
	layout->setSpacing(14);
	auto *instructions = new QLabel(tr("Drag to position your picture. Use the slider to zoom."));
	instructions->setWordWrap(true);
	layout->addWidget(instructions);
	auto *preview = new CropPreview(photo, 3);
	layout->addWidget(preview, 0, Qt::AlignCenter);
	auto *zoom = new QSlider(Qt::Horizontal);
	zoom->setRange(100, 400);
	zoom->setAccessibleName(tr("Zoom"));
	connect(zoom, &QSlider::valueChanged, preview, &CropPreview::setZoom);
	layout->addWidget(zoom);
	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	buttons->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("primarySave"));
	connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	layout->addWidget(buttons);
	if (EditorPanel::run(&dialog, parent, zoom, QStringLiteral("bannerCrop")) != QDialog::Accepted)
		return {};
	// Render into a fresh image so camera/location metadata never enters the shared PNG.
	QImage image(300, 100, QImage::Format_RGB32);
	image.fill(Qt::black);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::SmoothPixmapTransform);
	painter.drawImage(image.rect(), photo, preview->crop);
	painter.end();
	QByteArray bytes;
	QBuffer out(&bytes);
	out.open(QIODevice::WriteOnly);
	image.save(&out, "PNG");
	if (bytes.size() > ServerAvatar::MaxProfileBanner) {
		bytes.clear();
		out.seek(0);
		image.convertToFormat(QImage::Format_Indexed8).save(&out, "PNG");
	}
	return ServerAvatar::validProfileBanner(bytes) ? bytes : QByteArray();
}
