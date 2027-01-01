// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "VideoPreview.h"

#include "VideoLimits.h"
#include "SkinColors.h"
#ifdef USE_VIDEO_CODEC
# include "VideoEncoder.h"
# include <QElapsedTimer>
# include <QFutureWatcher>
# include <algorithm>
# include <functional>
# include <QImage>

# include <QTimer>
extern "C" {
# include <libswscale/swscale.h>
}
#endif

#include <QAction>
#include <QGraphicsOpacityEffect>
#include <QPropertyAnimation>
#include <QtConcurrentRun>
#include <QShowEvent>
#include <QCameraDevice>
#include <QGuiApplication>
#include <QHelpEvent>
#include <QHideEvent>
#include <QInputDialog>
#include <QMediaDevices>
#include <QMessageBox>
#include <QMenu>
#include <QPermission>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <array>
#include <QIcon>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QMouseEvent>
#include <QToolButton>
#include <QStyleOptionToolButton>
#include <QStylePainter>
#include <QScreen>
#include <QKeyEvent>
#include <QScrollBar>
#include <QStringList>
#include <QVideoFrame>
#include <QVideoSink>

namespace {
QImage streamThumbnail(const QImage &image) {
	if (image.isNull())
		return {};
	const QSize size(VideoLimits::PreviewWidth, VideoLimits::PreviewHeight);
	auto scaled = image.scaled(size, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
	if (scaled.size() == size)
		return scaled;
	QRect crop(QPoint(), size);
	crop.moveCenter(scaled.rect().center());
	return scaled.copy(crop);
}

#ifdef USE_VIDEO_CODEC
class CodecPreview : public QObject {
public:
	CodecPreview(QVideoSink &sink, QAction &action, QObject *parent, int fps, int bitrate, QSize limit, bool screenShare = false,
				 std::function< void(CodecPreview &, QSize, const VideoEncoder::Packet &) > output = {})
		: QObject(parent), m_sink(sink), m_action(action), m_fps(fps), m_bitrate(bitrate), m_limit(limit), m_screenShare(screenShare), m_output(std::move(output)) {
		m_timer.setTimerType(Qt::PreciseTimer);
		m_timer.setInterval(1000 / fps);
		m_recovery.setInterval(10000);
		connect(&m_recovery, &QTimer::timeout, this, [this]() {
			if (m_detailReduction > 0) {
				--m_detailReduction;
				refresh(m_timer.isActive());
			} else if (m_bitrate.restore())
				refresh(m_timer.isActive());
			else
				m_recovery.stop();
		});
		connect(&sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
			m_pending = frame.isValid();
			if (!m_pending)
				m_state.reset();
		});
		connect(&action, &QAction::toggled, this, [this](bool enabled) {
			if (enabled) {
				m_pending = m_sink.videoFrame().isValid();
				m_timer.start();
			} else {
				m_timer.stop();
				m_recovery.stop();
				m_bitrate.reset(m_bitrate.target());
				m_limit = m_initialLimit;
				m_fixedSize = {};
				m_detailReduction = 0;
				m_failures = 0;
				m_state.reset();
			}
		});
		connect(&m_result, &QFutureWatcher< std::optional< VideoEncoder::Packet > >::finished, this, [this]() {
			m_busy = false;
			const auto finishedState = std::move(m_jobState);
			if (finishedState != m_state || !m_action.isChecked())
				return;
			if (const auto packet = m_result.result()) {
				m_failures = 0;
				if (m_output)
					m_output(*this, finishedState->size, *packet);
				else
					m_action.setToolTip(VideoPreview::tr("Latest VP8 frame: %1 bytes (local only)").arg(packet->bytes.size()));
			} else if (m_screenShare && finishedState->missingBuffer) {
				// Leave m_pending alone. Only a new buffer can recover from a
				// stale capture surface, even when a resize lasts several seconds.
				m_state.reset();
			} else if (m_screenShare && ++m_failures <= 4) {
				refresh(true);
			} else {
				m_action.setToolTip(VideoPreview::tr("VP8 encoder unavailable"));
				m_action.setChecked(false);
			}
		});
		connect(&m_timer, &QTimer::timeout, this, &CodecPreview::encodeLatest);
	}

	void setProfile(int fps, int bitrate) {
		if (m_fps == fps && m_bitrate.target() == bitrate)
			return;
		m_fps = fps;
		m_timer.setInterval(1000 / fps);
		m_recovery.stop();
		m_bitrate.reset(bitrate);
		refresh(m_timer.isActive());
	}

	const QByteArray &preview() const { return m_state->preview; }

	void fixSize(QSize size) { m_fixedSize = size; }

	bool retryOversizedFrame(QSize size, bool announced) {
		if (announced) {
			if (!m_bitrate.reduce()) {
				// A new VP8 keyframe can exceed the burst even at minimum
				// bitrate. Reduce detail without changing the advertised canvas.
				if (!m_screenShare || m_detailReduction >= 3)
					return false;
				++m_detailReduction;
			}
			m_recovery.start();
		} else {
			// Choose dimensions once, before the server advertises them to viewers.
			if (size.width() <= 320 || size.height() <= 180)
				return false;
			// Keep both dimensions even for I420 on common widescreen sources.
			if (size.width() * 9 == size.height() * 16) {
				const int units = qMax(10, size.width() * 3 / 128);
				m_limit = QSize(units * 32, units * 18);
			} else {
				m_limit = size * 0.75;
			}
		}
		refresh(true);
		return true;
	}

	void backOff() {
		m_bitrate.reduce();
		m_recovery.start();
		refresh(true);
	}

	void refresh(bool active) {
		m_state.reset();
		m_pending = active && m_sink.videoFrame().isValid();
		if (active)
			m_timer.start();
		else
			m_timer.stop();
	}

private:
	struct EncodingState {
		QByteArray preview;
		QSize size;
		QSize sourceSize;
		bool missingBuffer = false;
		QElapsedTimer resizeKeyframe;
		std::unique_ptr< VideoEncoder > encoder;
		std::unique_ptr< SwsContext, decltype(&sws_freeContext) > scaler{ nullptr, &sws_freeContext };
		std::vector< std::uint8_t > pixels;
	};

	void encodeLatest() {
		if (m_busy || !m_pending)
			return;
		m_pending = false;
		const auto frame = m_sink.videoFrame();
		if (!frame.isValid() || frame.width() < 2 || frame.height() < 2)
			return;
		if (!m_state)
			m_state = std::make_shared< EncodingState >();
		m_jobState = m_state;
		m_busy = true;
		m_result.setFuture(QtConcurrent::run(&CodecPreview::encodeImage, m_jobState, frame, m_limit,
													m_fixedSize, m_fps, m_bitrate.current(), m_screenShare, m_detailReduction));
	}

	static std::optional< VideoEncoder::Packet > encodeImage(const std::shared_ptr< EncodingState > &state,
												 const QVideoFrame &captured, QSize limit, QSize fixed, int fps, int bitrate, bool screenShare, int detailReduction) {
		state->missingBuffer = true;
		auto image = captured.toImage();
		if (image.isNull())
			return std::nullopt;
		const auto sourceSize = image.size();
		if (detailReduction > 0) {
			const auto target = fixed / (1 << detailReduction);
			if (image.width() > target.width() || image.height() > target.height())
				image = image.scaled(target, Qt::KeepAspectRatio, Qt::SmoothTransformation);
		}
		// Let swscale consume native desktop pixels directly.
		AVPixelFormat format = AV_PIX_FMT_RGBA;
		if (image.format() == QImage::Format_RGB32 || image.format() == QImage::Format_ARGB32)
			format = AV_PIX_FMT_RGB32;
		else if (image.format() != QImage::Format_RGBA8888 && image.format() != QImage::Format_RGBX8888)
			image = image.convertToFormat(QImage::Format_RGBA8888);
		if (image.isNull())
			return std::nullopt;
		if (screenShare && !fixed.isValid()) {
			const auto tiny = streamThumbnail(image).convertToFormat(QImage::Format_RGB888);
			if (!tiny.isNull())
				state->preview = QByteArray(reinterpret_cast< const char * >(tiny.constBits()), VideoLimits::PreviewBytes);
		}
		auto size = image.size();
		if (fixed.isValid())
			size.scale(fixed, Qt::KeepAspectRatio);
		else if (size.width() > limit.width() || size.height() > limit.height())
			size.scale(limit, Qt::KeepAspectRatio);
		const int contentWidth = size.width() & ~1;
		const int contentHeight = size.height() & ~1;
		const int width = fixed.isValid() ? fixed.width() : contentWidth;
		const int height = fixed.isValid() ? fixed.height() : contentHeight;
		if (contentWidth < 2 || contentHeight < 2)
			return std::nullopt;
		state->missingBuffer = false;
		if (!state->encoder || state->size != QSize(width, height)) {
			state->size = QSize(width, height);
			state->encoder = VideoEncoder::create(width, height, fps, bitrate);
			if (!state->encoder)
				return std::nullopt;
		}
		state->scaler.reset(sws_getCachedContext(state->scaler.release(), image.width(), image.height(),
												format, contentWidth, contentHeight, AV_PIX_FMT_YUV420P,
												screenShare ? SWS_BILINEAR : SWS_FAST_BILINEAR, nullptr, nullptr, nullptr));
		if (!state->scaler)
			return std::nullopt;
		const auto area = static_cast< std::size_t >(width * height);
		auto &pixels = state->pixels;
		pixels.resize(area + area / 2);
		const std::uint8_t *source[] = { image.constBits(), nullptr, nullptr, nullptr };
		const int sourceStride[] = { static_cast< int >(image.bytesPerLine()), 0, 0, 0 };
		std::uint8_t *dest[] = { pixels.data(), pixels.data() + area, pixels.data() + area + area / 4, nullptr };
		// Center the resized capture on a black I420 canvas with chroma-aligned offsets.
		if (contentWidth != width || contentHeight != height) {
			std::fill_n(pixels.data(), area, 16);
			std::fill_n(pixels.data() + area, area / 2, 128);
			const int x = ((width - contentWidth) / 2) & ~1;
			const int y = ((height - contentHeight) / 2) & ~1;
			dest[0] += y * width + x;
			dest[1] += (y * width / 2 + x) / 2;
			dest[2] += (y * width / 2 + x) / 2;
		}
		const int destStride[] = { width, width / 2, width / 2, 0 };
		const int rows = sws_scale(state->scaler.get(), source, sourceStride, 0, image.height(), dest, destStride);
		if (rows == contentHeight) {
			// A continuous drag should not force a keyframe on every tick.
			const bool resized = screenShare && state->sourceSize != sourceSize
								 && (!state->resizeKeyframe.isValid() || state->resizeKeyframe.hasExpired(750));
			if (resized)
				state->resizeKeyframe.start();
			state->sourceSize = sourceSize;
			if (const auto packet = state->encoder->encode(pixels, resized))
				return packet;
		}
		return std::nullopt;
	}

	QVideoSink &m_sink;
	QAction &m_action;
	int m_fps;
	VideoLimits::Bitrate m_bitrate;
	QTimer m_recovery;
	QSize m_limit;
	const QSize m_initialLimit = m_limit;
	QSize m_fixedSize;
	int m_detailReduction = 0;
	int m_failures = 0;
	const bool m_screenShare;
	std::function< void(CodecPreview &, QSize, const VideoEncoder::Packet &) > m_output;
	QTimer m_timer;
	bool m_pending = false;
	bool m_busy = false;
	std::shared_ptr< EncodingState > m_state;
	std::shared_ptr< EncodingState > m_jobState;
	QFutureWatcher< std::optional< VideoEncoder::Packet > > m_result;
};
#endif
QString streamTitle(const QAction *action) {
	return action->text().replace(QStringLiteral("&&"), QStringLiteral("&"));
}

class StreamButton : public QToolButton {
public:
	using QToolButton::QToolButton;
	QSize minimumSizeHint() const override { return QSize(0, sizeHint().height()); }

protected:
	void paintEvent(QPaintEvent *) override {
		QStyleOptionToolButton option;
		initStyleOption(&option);
		const int padding = 2 * style()->pixelMetric(QStyle::PM_ButtonMargin, &option, this)
							+ (icon().isNull() ? 0 : iconSize().width() + 6);
		option.text = fontMetrics().elidedText(text(), Qt::ElideMiddle, qMax(0, width() - padding));
		option.text.replace(QLatin1Char('&'), QStringLiteral("&&"));
		QStylePainter painter(this);
		painter.drawComplexControl(QStyle::CC_ToolButton, option);
	}
};

class StreamOffer : public QToolButton {
public:
	using QToolButton::QToolButton;
	QImage backdrop;
	QString pauseCaption;
	QString owner;

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter painter(this);
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		painter.setRenderHint(QPainter::Antialiasing);
		QPainterPath outline;
		outline.addRoundedRect(rect(), 8, 8);
		painter.setClipPath(outline);
		painter.fillRect(rect(), palette().window());
		if (!backdrop.isNull()) {
			QRect cover(QPoint(), backdrop.size().scaled(size(), Qt::KeepAspectRatioByExpanding));
			cover.moveCenter(rect().center());
			painter.drawImage(cover, backdrop);
		}
		painter.fillRect(rect(), QColor(12, 14, 24, underMouse() ? 100 : 142));
		const auto caption = pauseCaption.isEmpty() ? VideoPreview::tr("Click to view") : pauseCaption;
		const auto metrics = fontMetrics();
		const int line = metrics.height();
		const int buttonWidth = qMin(width() - 8, metrics.horizontalAdvance(caption) + 28);
		const QRect button((width() - buttonWidth) / 2, (height() - line - 16) / 2, buttonWidth, line + 12);
		painter.setPen(Qt::NoPen);
		painter.setBrush(hasFocus() ? palette().highlight() : QBrush(QColor(16, 17, 26, 215)));
		painter.drawRoundedRect(button, 6, 6);
		painter.setPen(hasFocus() ? palette().color(QPalette::HighlightedText) : QColor(Qt::white));
		painter.drawText(button, Qt::AlignCenter, metrics.elidedText(caption, Qt::ElideRight, buttonWidth - 6));
		painter.setPen(Qt::white);
		icon().paint(&painter, QRect(8, height() - line - 6, 16, line));
		painter.drawText(QRect(30, height() - line - 6, width() - 38, line), Qt::AlignLeft | Qt::AlignVCenter,
						 metrics.elidedText(owner, Qt::ElideRight, width() - 38));
	}
};

enum class TileControl { Sound, Hide, PopOut, Restore, Fullscreen };

QIcon tileIcon(TileControl control) {
	QPixmap image(48, 48);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.scale(2, 2);
	painter.setPen(QPen(Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	switch (control) {
		case TileControl::Sound:
			painter.drawPolygon(QPolygonF{ {3, 9}, {7, 9}, {12, 5}, {12, 19}, {7, 15}, {3, 15} });
			painter.drawArc(QRectF(8, 6, 10, 12), -45 * 16, 90 * 16);
			painter.drawArc(QRectF(5, 2, 17, 20), -45 * 16, 90 * 16);
			break;
		case TileControl::Hide: {
			QPainterPath eye;
			eye.moveTo(2, 12);
			eye.cubicTo(7, 3, 17, 3, 22, 12);
			eye.cubicTo(17, 21, 7, 21, 2, 12);
			painter.drawPath(eye);
			painter.drawEllipse(QPoint(12, 12), 3, 3);
			painter.drawLine(3, 3, 21, 21);
			break;
		}
		case TileControl::PopOut:
			painter.drawPolyline(QPolygonF{ {10, 5}, {4, 5}, {4, 20}, {19, 20}, {19, 14} });
			painter.drawPolyline(QPolygonF{ {13, 3}, {21, 3}, {21, 11} });
			painter.drawLine(21, 3, 11, 13);
			break;
		case TileControl::Restore:
			painter.drawRoundedRect(QRectF(3, 4, 18, 16), 2, 2);
			painter.drawLine(12, 4, 12, 20);
			painter.drawLine(3, 12, 21, 12);
			break;
		case TileControl::Fullscreen:
			for (int corner = 0; corner < 4; ++corner) {
				painter.drawPolyline(QPolygonF{ {4, 10}, {4, 4}, {10, 4} });
				painter.translate(24, 0);
				painter.rotate(90);
			}
			break;
	}
	painter.end();
	return QIcon(image);
}

// Animation belongs to the tile, so removing a feed also cancels its motion.
QRect stopTileMotion(QWidget *tile) {
	// Grabbing a departing neighbour can activate Qt's layout and briefly restore
	// the destination rectangle. Retarget from the last animated value instead.
	auto *motion = tile->findChild<QPropertyAnimation *>(QStringLiteral("gridMove"), Qt::FindDirectChildrenOnly);
	const auto current = motion && motion->state() == QAbstractAnimation::Running
		? motion->currentValue().toRect() : tile->geometry();
	delete motion;
	return current;
}

void fadeTile(QWidget *tile, bool entering) {
	auto *effect = new QGraphicsOpacityEffect(tile);
	effect->setOpacity(entering ? 0.0 : 1.0);
	tile->setGraphicsEffect(effect);
	auto *fade = new QPropertyAnimation(effect, "opacity", effect);
	fade->setStartValue(effect->opacity());
	fade->setEndValue(entering ? 1.0 : 0.0);
	fade->setEasingCurve(QEasingCurve::OutCubic);
	fade->setDuration(entering ? 180 : 135);
	// Drop the effect after entry to keep live video on its normal paint path.
	QObject::connect(fade, &QPropertyAnimation::finished, tile, [tile, entering]() {
		if (entering)
			tile->setGraphicsEffect(nullptr);
		else
			tile->deleteLater();
	}, Qt::QueuedConnection);
	fade->start();
}

void fadeDepartingTile(QWidget *tile) {
	if (!tile->isVisible() || tile->isWindow() || tile->visibleRegion().isEmpty()
		|| !tile->style()->styleHint(QStyle::SH_Widget_Animate))
		return;
	// Release the actual widget and its video sink immediately. Only the last
	// visible pixels remain, with no input or focus while they fade.
	auto *still = new QLabel(tile->parentWidget());
	still->setObjectName(QStringLiteral("departingTile"));
	still->setAttribute(Qt::WA_TransparentForMouseEvents);
	still->setGeometry(tile->geometry());
	still->setPixmap(tile->grab());
	still->lower();
	fadeTile(still, false);
	still->show();
}

// Each section of the outline drifts to a new radius independently. Smooth
// interpolation in time and around the perimeter keeps the seam continuous.
class SpeechWave {
	struct Point {
		qreal start = QRandomGenerator::global()->generateDouble();
		qreal end = QRandomGenerator::global()->generateDouble();
		qreal progress = QRandomGenerator::global()->generateDouble();
		qreal speed = 0.7 + QRandomGenerator::global()->generateDouble() * 0.6;

		qreal value() const {
			return start + (end - start) * progress * progress * (3 - 2 * progress);
		}
	};
	std::array<Point, 9> points;

public:
	void advance(float level) {
		for (auto &point : points) {
			point.progress += point.speed * (0.012 + 0.062 * level);
			if (point.progress >= 1) {
				point.progress -= 1;
				point.start = point.end;
				point.end = QRandomGenerator::global()->generateDouble();
			}
		}
	}

	qreal radius(qreal fraction) const {
		const qreal position = fraction * static_cast<qreal>(points.size());
		const auto i = static_cast<std::size_t>(position);
		const auto t = position - static_cast<qreal>(i);
		const auto a = points[i].value();
		const auto b = points[(i + 1) % points.size()].value();
		return a + (b - a) * t * t * (3 - 2 * t);
	}
};

class ParticipantTile : public QToolButton {
public:
	QIcon status;
	float level = 0;
	std::array<SpeechWave, 2> waves;
	using QToolButton::QToolButton;

protected:
	void paintEvent(QPaintEvent *) override {
		QPainter painter(this);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.setPen(Qt::NoPen);
		painter.setBrush(palette().window());
		painter.drawRoundedRect(rect(), 8, 8);
		auto tint = palette().color(QPalette::Highlight);
		tint.setAlpha(24);
		painter.setBrush(tint);
		painter.drawRoundedRect(rect(), 8, 8);
		if (!status.isNull())
			status.paint(&painter, QRect(width() - 26, 6, 20, 20));
		const int line = fontMetrics().height();
		// Reserve the maximum pulse on both sides so the name stays still as the level changes.
		const int available = qMax(1, qMin(width() - 8, height() - line - 12));
		const int spread = qMin(isChecked() ? 42 : 28, qMax(0, (available - 78) / 4));
		const int edge = qMin(available - 2 * spread, isChecked() ? 240 : 160);
		const int top = (height() - edge - line - 6) / 2;
		const QRect bounds((width() - edge) / 2, top, edge, edge);
		const qreal inset = edge * 0.022 * (1.0 - level);
		const QRectF picture = QRectF(bounds).adjusted(inset, inset, -inset, -inset);
		if (level > 0.01f && spread > 0) {
			const qreal gap = qMin(4, spread / 4);
			const qreal reach = (spread - gap) * (0.25 + 0.75 * level);
			const qreal radius = picture.width() * 12.0 / 128.0;
			// Interpolate between rounded contours to keep the waves clear of the avatar and caption.
			QPainterPath inner, outer;
			inner.addRoundedRect(QRectF(picture).adjusted(-gap, -gap, gap, gap), radius + gap, radius + gap);
			const qreal extent = gap + reach;
			outer.addRoundedRect(QRectF(picture).adjusted(-extent, -extent, extent, extent),
								 radius + extent, radius + extent);
			for (std::size_t layer : { 1u, 0u }) {
				const auto sample = [&](int index) {
					const qreal t = (index % 32) / 32.0;
					const qreal ripple = waves[layer].radius(t);
					const qreal weight = layer == 0 ? 0.30 + 0.36 * ripple : 0.66 + 0.34 * ripple;
					const auto start = inner.pointAtPercent(t);
					return start + (outer.pointAtPercent(t) - start) * weight;
				};
				QPainterPath wave;
				auto current = sample(0);
				wave.moveTo((sample(31) + current) / 2);
				for (int i = 1; i <= 32; ++i) {
					const auto next = sample(i);
					wave.quadTo(current, (current + next) / 2);
					current = next;
				}
				wave.closeSubpath();
				wave.addPath(inner);
				tint.setAlphaF((layer == 0 ? 0.34f : 0.20f) * level);
				painter.fillPath(wave, tint);
			}
		}
		painter.setRenderHint(QPainter::SmoothPixmapTransform);
		const auto avatar = icon().pixmap(bounds.size(), devicePixelRatioF());
		painter.drawPixmap(picture, avatar, QRectF(avatar.rect()));
		const QRect caption(8, bounds.bottom() + spread + 7, qMax(0, width() - 16), line);
		painter.setPen(palette().color(QPalette::WindowText));
		painter.drawText(caption, Qt::AlignCenter, fontMetrics().elidedText(text(), Qt::ElideRight, caption.width()));
	}
};

class VideoTile : public QWidget {
public:
	VideoTile(const QString &title, QSize sourceRatio, QWidget *parent)
		: QWidget(parent), button(title, this), m_sourceRatio(sourceRatio) {
		button.setToolTip(title);
	}

	QPushButton button;

	void setFocused(bool focused) {
		m_focused = focused;
		fitButton(size());
	}

protected:
	void resizeEvent(QResizeEvent *event) override {
		QWidget::resizeEvent(event);
		fitButton(event->size());
	}

private:
	void fitButton(QSize available) {
		QSize frame = available;
		if (m_focused)
			frame = m_sourceRatio.scaled(available, Qt::KeepAspectRatio);
		QRect bounds(QPoint(), frame);
		bounds.moveCenter(rect().center());
		button.setGeometry(bounds);
		const auto title = button.toolTip();
		const int width = qMax(0, bounds.width() - 16);
		const auto metrics = button.fontMetrics();
		const auto parts = title.split(QStringLiteral(" · "));
		if (parts.size() == 2 && bounds.height() >= 2 * metrics.height() + 8)
			button.setText(metrics.elidedText(parts.first(), Qt::ElideRight, width) + QLatin1Char('\n')
						   + metrics.elidedText(parts.last(), Qt::ElideRight, width));
		else
			button.setText(metrics.elidedText(title, Qt::ElideRight, width));
	}

	QSize m_sourceRatio;
	bool m_focused = false;
};

int selectSource(QWidget &parent, const QString &title, const QStringList &sources) {
	if (sources.isEmpty()) {
		return -1;
	}
	bool accepted = false;
	const QString selected =
		QInputDialog::getItem(&parent, title, VideoPreview::tr("Source:"), sources, 0, false, &accepted);
	return accepted ? static_cast< int >(sources.indexOf(selected)) : -1;
}
} // namespace

QImage VideoSurface::thumbnail() const {
	return streamThumbnail(m_image);
}

VideoSurface::VideoSurface(QWidget *parent, bool remote) : QWidget(parent) {
	setAttribute(Qt::WA_OpaquePaintEvent);
	m_refresh.setSingleShot(true);
	// Remote frames are already paced by the decoder. Throttle raw local capture only.
	m_refresh.setInterval(remote ? 0 : 33);
	connect(&m_refresh, &QTimer::timeout, this, &VideoSurface::renderLatest);
	connect(&m_sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &frame) {
		m_pending = frame.isValid();
		if (!m_pending) {
			m_discardResult = true;
			m_image = {};
			update();
		} else if (isVisible() && !m_refresh.isActive()) {
			m_refresh.start();
		}
	});
	connect(&m_conversion, &QFutureWatcher< QImage >::finished, this, [this]() {
		if (!m_discardResult && isVisible()) {
			m_image = m_conversion.result();
			update();
		}
		if (m_pending && isVisible() && !m_refresh.isActive())
			m_refresh.start();
	});
}

void VideoSurface::showEvent(QShowEvent *event) {
	QWidget::showEvent(event);
	m_pending = m_sink.videoFrame().isValid();
	if (m_pending)
		m_refresh.start();
}

void VideoSurface::renderLatest() {
	if (!m_pending || !isVisible() || m_conversion.isRunning())
		return;
	m_pending = false;
	m_discardResult = false;
	const auto frame = m_sink.videoFrame();
	const QSize target = size() * devicePixelRatioF();
	m_conversion.setFuture(QtConcurrent::run([frame, target, aspect = m_aspect]() {
		auto image = frame.toImage();
		if (image.isNull() || target.isEmpty())
			return image;
		const auto scaled = image.size().scaled(target, aspect);
		if (!scaled.isEmpty() && scaled.width() < image.width())
			return image.scaled(scaled, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
		return image;
	}));
}

void VideoSurface::resizeEvent(QResizeEvent *event) {
	QWidget::resizeEvent(event);
	// Re-render static screen shares at the new tile resolution.
	if (m_sink.videoFrame().isValid()) {
		m_pending = true;
		m_refresh.start();
	}
}

void VideoSurface::setAspectRatioMode(Qt::AspectRatioMode mode) {
	if (m_aspect != mode) {
		m_aspect = mode;
		m_pending = m_sink.videoFrame().isValid();
		if (m_pending)
			m_refresh.start();
		update();
	}
}

void VideoSurface::paintEvent(QPaintEvent *) {
	QPainter painter(this);
	painter.fillRect(rect(), Qt::black);
	if (m_image.isNull())
		return;
	QRect target(QPoint(), m_image.size().scaled(size(), m_aspect));
	target.moveCenter(rect().center());
	painter.setRenderHint(QPainter::SmoothPixmapTransform, target.size() != m_image.size());
	painter.drawImage(target, m_image);
}

QIcon VideoPreview::controlIcon(ControlIcon type, const QPalette &palette, bool stopping) {
	QPixmap image(48, 48);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.scale(2, 2);
	const auto color = stopping ? SkinColors::alert : palette.color(QPalette::ButtonText);
	painter.setPen(QPen(color, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	switch (type) {
		case ControlIcon::Camera:
			painter.drawRoundedRect(QRectF(2, 6, 13, 12), 2, 2);
			painter.drawPolyline(QPolygonF{ {15, 10}, {22, 6}, {22, 18}, {15, 14} });
			break;
		case ControlIcon::Screen:
			painter.drawRoundedRect(QRectF(2, 4, 20, 13), 2, 2);
			painter.drawLine(12, 17, 12, 21);
			painter.drawLine(8, 21, 16, 21);
			break;
	}
	if (stopping) {
		painter.setCompositionMode(QPainter::CompositionMode_Clear);
		painter.setPen(QPen(color, 5.0, Qt::SolidLine, Qt::RoundCap));
		painter.drawLine(3, 21, 21, 3);
		painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
		painter.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
		painter.drawLine(3, 21, 21, 3);
	}
	painter.end();
	return QIcon(image);
}

VideoPreview::VideoPreview(QWidget *parent)
	: QWidget(parent), m_session(this), m_cameraSession(this), m_screen(createScreenCapture()), m_window(this), m_camera(this),
	  m_scroll(this), m_sources(this), m_sourceLayout(&m_sources),
	  m_hiddenTiles(&m_sources), m_video(this), m_cameraVideo(this), m_cameraStatus(this),
	  m_status(this),
	  m_grid(this), m_gridLayout(&m_grid), m_layout(this) {
	setObjectName(QLatin1String("VideoPreview"));
	setAttribute(Qt::WA_StyledBackground);
	setStyleSheet(QStringLiteral("QWidget#VideoPreview { background: palette(base); border-radius: 10px; }"));
	setMinimumHeight(160);
	m_status.setWordWrap(true);
	m_status.setObjectName(QLatin1String("VideoPreviewStatus"));
	m_status.setTextFormat(Qt::PlainText);
	m_playbackGrace.setSingleShot(true);
	m_playbackGrace.setInterval(500);
	connect(&m_playbackGrace, &QTimer::timeout, this, [this]() {
		if (!m_panelSuspended && !m_gridFolded)
			return;
		m_stopping = true;
		const auto videos = m_remoteVideos;
		for (const auto &slot : m_offers) {
			if (!slot.video || !slot.video->parentWidget()->isWindow())
				slot.action->setChecked(false);
		}
		for (auto *video : videos) {
			if (!video->parentWidget()->isWindow())
				removeRemoteVideo(video);
		}
		if (m_remoteVideos.isEmpty())
			emit remotePlaybackStopped();
		m_stopping = false;
	});
	m_layout.setContentsMargins(8, 8, 8, 8);
	m_status.hide();
	setSharingAvailable(false);
	m_error.setObjectName(QStringLiteral("videoError"));
	m_error.setTextFormat(Qt::PlainText);
	m_error.setWordWrap(true);
	m_error.hide();
	m_layout.addWidget(&m_error);
	m_sourceLayout.setContentsMargins(0, 0, 0, 0);
	auto *displayPane = createVideoPane(&m_video, tr("Your screen"), nullptr, false);
	displayPane->setObjectName(QStringLiteral("DisplayPreviewPane"));
	auto *cameraPane = createVideoPane(&m_cameraVideo, tr("Your camera"), nullptr, true);
	cameraPane->setObjectName(QStringLiteral("CameraPreviewPane"));
	static_cast< QGridLayout * >(cameraPane->layout())->addWidget(&m_cameraStatus, 0, 0, Qt::AlignTop);
	m_cameraStatus.setTextFormat(Qt::PlainText);
	m_cameraStatus.setWordWrap(true);
	cameraPane->hide();
	m_scroll.setFrameShape(QFrame::NoFrame);
	m_scroll.setWidgetResizable(true);
	m_scroll.setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	m_scroll.setWidget(&m_sources);
	m_scroll.viewport()->installEventFilter(this);
	m_sources.installEventFilter(this);
	m_sources.setAutoFillBackground(false);
	m_scroll.viewport()->setAutoFillBackground(false);
	m_hiddenTiles.hide();
	m_layout.addWidget(&m_scroll, 1);
	layoutRemoteVideos();
	m_sourceLayout.setSpacing(6);
	m_layout.addWidget(&m_grid, 1);
	m_grid.hide();
	m_layout.addWidget(&m_status);
	m_session.setVideoSink(m_video.videoSink());
	m_cameraSession.setVideoSink(m_cameraVideo.videoSink());
#ifdef USE_VIDEO_CODEC
	auto addShare = [this](Publication &share, bool camera, QVideoSink &sink) {
		auto *action = new QAction(this);
		share.action = action;
		share.control = new QAction(this);
		share.control->setVisible(false);
		share.control->setCheckable(true);
		share.control->setObjectName(camera ? QStringLiteral("cameraControl") : QStringLiteral("screenControl"));
		updateShareControl(share);
		connect(share.control, &QAction::triggered, this, [this, &share, camera]() {
			if (share.awaitingFrame || share.action->isChecked()) {
				if (camera) {
					stopCamera();
					m_cameraStatus.parentWidget()->hide();
				} else {
					stopDisplay();
					m_video.parentWidget()->hide();
					m_status.clear();
					m_status.hide();
				}
				finishStoppingCapture();
			} else {
				m_error.hide();
				emit sourceRequested();
				if (camera)
					previewCamera();
				else
					previewScreen();
			}
			updateShareControl(share);
		});
		action->setObjectName(camera ? QStringLiteral("shareCamera") : QStringLiteral("shareScreen"));
		action->setCheckable(true);
		action->setEnabled(false);
		connect(&sink, &QVideoSink::videoFrameChanged, action, [this, &share, action, camera](const QVideoFrame &frame) {
			// Buffer renegotiation can last for the entire resize gesture.
			// The capture object's activeChanged/errorOccurred signals end a share.
			if (!frame.isValid() && !camera && action->isChecked())
				return;
			if (!frame.isValid())
				action->setChecked(false);
			action->setEnabled(frame.isValid());
			if (frame.isValid() && share.awaitingFrame && m_sharingAvailable) {
				share.awaitingFrame = false;
				action->setChecked(true);
			}
		});
		connect(action, &QAction::toggled, this, [this, &share, camera, &sink](bool enabled) {
			updateShareControl(share);
			emit sharingChanged(isSharing());
			if (!enabled) {
				if (share.stream)
					emit publishStopped(share.stream);
				share.stream = share.request = 0;
				share.number = 0;
				share.viewers = 0;
				share.tcpViewer = false;
				emit transportChanged(camera, m_tcpTransport);
				share.size = {};
				if (!share.previewText.isEmpty()) {
					(camera ? m_cameraStatus : m_status).setText(share.previewText);
					share.previewText.clear();
				}
				return;
			}
			share.action->setToolTip(QString());
			if (!sink.videoFrame().isValid()) {
				share.action->setChecked(false);
				return;
			}
			auto &label = camera ? m_cameraStatus : m_status;
			share.previewText = label.text();
			label.setText(tr("Waiting for server approval…"));
		});
		connect(action, &QAction::toggled, this, [this, camera, action](bool enabled) {
			if (!enabled && action->toolTip() == tr("VP8 encoder unavailable"))
				(camera ? m_cameraStatus : m_status).setText(tr("VP8 encoder unavailable"));
		});
		auto *encoder = new CodecPreview(sink, *action, this, camera ? 15 : VideoLimits::ScreenFps,
						 camera ? 300000 : VideoLimits::ScreenBitrate,
						 camera ? QSize(640, 360) : QSize(1280, 720), !camera,
						 [this, &share, camera](CodecPreview &codec, QSize size, const VideoEncoder::Packet &packet) {
			// Leave space for fragment headers within the relay burst limits.
			if (!VideoLimits::fitsBurst(packet.bytes.size(), m_tcpTransport || share.tcpViewer)) {
				if (codec.retryOversizedFrame(size, share.request != 0))
					return;
				share.action->setChecked(false);
				(camera ? m_cameraStatus : m_status).setText(tr("Video frame too large. Try a smaller source."));
				return;
			}
			if (!share.request) {
				share.request = m_nextRequest++;
				share.size = size;
				codec.fixSize(size);
				const auto request = share.request;
				QTimer::singleShot(5000, this, [this, request]() { rejectShare(request, tr("The server did not respond. Try again.")); });
				emit publishRequested(camera, size, request, m_channel, camera ? QByteArray() : codec.preview());
				return;
			}
			if (size != share.size) {
				share.action->setChecked(false);
				return;
			}
			if (!share.stream || !share.viewers || (!share.number && !packet.keyframe))
				return;
			emit encodedFrame(share.stream, share.number++, packet.keyframe,
							  QByteArray(reinterpret_cast< const char * >(packet.bytes.data()),
										 static_cast< qsizetype >(packet.bytes.size())));
		});
		connect(this, &VideoPreview::transportChanged, encoder, [encoder, camera](bool source, bool tcp) {
			if (source != camera)
				return;
			if (camera)
				encoder->setProfile(15, tcp ? 180000 : 300000);
			else if (tcp)
				encoder->setProfile(VideoLimits::TcpScreenFps, VideoLimits::TcpScreenBitrate);
			else
				encoder->setProfile(VideoLimits::ScreenFps, VideoLimits::ScreenBitrate);
		});
		connect(this, &VideoPreview::publicationDropped, encoder, [encoder, camera](bool source) {
			if (source == camera)
				encoder->backOff();
		});
		connect(this, &VideoPreview::refreshPublication, encoder, [encoder, camera](bool source, bool active) {
			if (source == camera)
				encoder->refresh(active);
		});
	};
	addShare(m_displayShare, false, *m_video.videoSink());
	addShare(m_cameraShare, true, *m_cameraVideo.videoSink());
#endif
#if defined(USE_VIDEO_CODEC) && defined(VIDEO_TEST_TOOLS)
	auto *codec = new QAction(tr("Test VP8 locally"), this);
	codec->setObjectName(QStringLiteral("testCodec"));
	codec->setCheckable(true);
	new CodecPreview(*m_video.videoSink(), *codec, this, VideoLimits::ScreenFps, VideoLimits::ScreenBitrate, QSize(1280, 720));
	new CodecPreview(*m_cameraVideo.videoSink(), *codec, this, 15, 300000, QSize(640, 360));
#endif
	m_cameraSession.setObjectName(QStringLiteral("CameraCaptureSession"));
	connect(&m_window, &QWindowCapture::errorOccurred, this, [this](QWindowCapture::Error, const QString &error) {
		if (m_session.windowCapture() == &m_window) {
			showError(error);
		}
	});
	connect(&m_camera, &QCamera::errorOccurred, this, [this](QCamera::Error, const QString &error) {
		if (m_cameraSession.camera() == &m_camera) {
			showCameraError(error);
		}
	});
	connect(&m_window, &QWindowCapture::activeChanged, this, [this](bool active) {
		if (!active && m_session.windowCapture() == &m_window) {
			showError(tr("Window capture ended."));
		}
	});
	connect(&m_camera, &QCamera::activeChanged, this, [this](bool active) {
		if (!active && m_cameraSession.camera() == &m_camera) {
			showCameraError(tr("Camera capture ended."));
		}
	});
	hide();
}

QScreenCapture *VideoPreview::createScreenCapture() {
	auto *capture = new QScreenCapture(this);
	connect(capture, &QScreenCapture::errorOccurred, this, [this, capture](QScreenCapture::Error, const QString &error) {
		if (m_session.screenCapture() == capture)
			showError(error);
	});
	connect(capture, &QScreenCapture::activeChanged, this, [this, capture](bool active) {
		if (!active && m_session.screenCapture() == capture)
			showError(tr("Screen capture ended."));
	});
	return capture;
}

VideoPreview::~VideoPreview() {
	stop();
}

void VideoPreview::beginPreview(const QString &source) {
	if (!m_grid.isHidden())
		stop();
	stopDisplay();
	m_video.parentWidget()->show();
	layoutRemoteVideos();
	m_status.show();
	m_status.setText(source);
	m_displayShare.awaitingFrame = m_sharingAvailable;
	if (m_displayShare.control)
		updateShareControl(m_displayShare);
	show();
	emit previewVisible(true);
}

void VideoPreview::showGridDemo() {
	stop();
	m_status.show();
	m_status.setText(tr("Video grid demo — simulated feeds"));
	if (m_tiles.isEmpty()) {
		const QStringList sources{ tr("Alice · Screen"), tr("Boris · Screen"), tr("Alice · Camera"),
								   tr("Boris · Camera"), tr("Max · Camera"), tr("Sonya · Camera") };
		const QList< QSize > ratios{ QSize(21, 9), QSize(9, 16), QSize(4, 3),
										QSize(16, 9), QSize(16, 9), QSize(16, 9) };
		for (qsizetype index = 0; index < sources.size(); ++index) {
			auto *container = new VideoTile(sources.at(index), ratios.at(index), &m_grid);
			auto *tile = &container->button;
			connect(tile, &QPushButton::clicked, this, [this, tile]() {
				layoutTiles(m_focused == tile ? nullptr : tile);
			});
			m_tiles.append(tile);
		}
	}
	layoutTiles(nullptr);
	m_video.parentWidget()->hide();
	layoutRemoteVideos();
	setMinimumHeight(260);
	m_grid.show();
	show();
	emit previewVisible(true);
}

void VideoPreview::layoutTiles(QPushButton *focused) {
	m_focused = focused;
	while (auto *item = m_gridLayout.takeAt(0))
		delete item;
	const int columns = width() < 340 ? 2 : 3;
	m_gridLayout.setRowStretch(0, 1);
	m_gridLayout.setRowStretch(1, focused ? 0 : 1);
	m_gridLayout.setRowStretch(2, !focused && columns == 2 ? 1 : 0);
	int position = 0;
	for (auto *tile : m_tiles) {
		auto *cell = static_cast< VideoTile * >(tile->parentWidget());
		cell->setFocused(tile == focused);
		cell->setVisible(!focused || tile == focused);
		if (focused && tile != focused)
			continue;
		m_gridLayout.addWidget(cell, position / columns, position % columns);
		++position;
	}
}

void VideoPreview::addStreamOffer(QAction *action, bool camera, const QByteArray &preview) {
	auto *offer = new StreamOffer(&m_sources);
	offer->setObjectName(QStringLiteral("streamOffer"));
	offer->owner = action->iconText();
	auto tagPalette = palette();
	tagPalette.setColor(QPalette::ButtonText, Qt::white);
	offer->setIcon(controlIcon(camera ? ControlIcon::Camera : ControlIcon::Screen, tagPalette));
	if (!camera && preview.size() == VideoLimits::PreviewBytes) {
		const QImage tiny(reinterpret_cast< const uchar * >(preview.constData()), VideoLimits::PreviewWidth,
						  VideoLimits::PreviewHeight, VideoLimits::PreviewWidth * 3, QImage::Format_RGB888);
		offer->backdrop = tiny.copy();
	}
	offer->setText(tr("Watch %1").arg(streamTitle(action)));
	offer->setToolTip(offer->text());
	offer->setAccessibleName(offer->text());
	offer->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
	offer->setCursor(Qt::PointingHandCursor);
	offer->setFocusPolicy(Qt::StrongFocus);
	offer->installEventFilter(this);
	offer->setVisible(!action->isChecked());
	m_offers.append(StreamSlot{ action, offer, nullptr, PauseReason::None, !camera });
	connect(offer, &QToolButton::clicked, action, [action]() { action->setChecked(true); });
	connect(action, &QAction::toggled, offer, [this, offer, action](bool watching) {
		if (watching && m_tcpTransport)
			limitTcpPlayback(action);
		for (auto &slot : m_offers) {
			if (slot.action != action)
				continue;
			if (watching) {
				slot.pause = PauseReason::None;
				slot.optedOut = false;
			} else if (!m_stopping) {
				if (slot.pause == PauseReason::None)
					slot.optedOut = true;
				if (slot.video) {
					const auto still = slot.video->thumbnail();
					if (!still.isNull())
						offer->backdrop = still;
				}
			}
			if (slot.pause == PauseReason::Stalled) {
				offer->pauseCaption = tr("Retry video");
				offer->setText(tr("Resume %1 · Connection interrupted").arg(streamTitle(action)));
			} else if (slot.pause == PauseReason::TcpLimit) {
				offer->pauseCaption = tr("Switch stream");
				offer->setText(tr("Resume %1 · TCP allows one stream").arg(streamTitle(action)));
			} else {
				offer->pauseCaption.clear();
				offer->setText(tr("Watch %1").arg(streamTitle(action)));
			}
			offer->setToolTip(offer->text());
			offer->setAccessibleName(offer->text());
			break;
		}
		offer->setVisible(!watching);
		if (!watching && !m_stopping)
			QTimer::singleShot(0, this, &VideoPreview::startAvailableStreams);
		layoutRemoteVideos();
	});
	connect(action, &QObject::destroyed, offer, [this, offer]() {
		m_offers.removeIf([offer](const StreamSlot &slot) { return slot.offer == offer; });
		if (!m_stopping)
			fadeDepartingTile(offer);
		offer->hide();
		offer->deleteLater();
		QTimer::singleShot(0, this, &VideoPreview::startAvailableStreams);
		layoutRemoteVideos();
		if (m_participants.isEmpty() && m_offers.isEmpty() && m_remoteVideos.isEmpty() && m_video.parentWidget()->isHidden()
			&& m_cameraStatus.parentWidget()->isHidden())
			stop();
	});
	layoutRemoteVideos();
}

void VideoPreview::setParticipants(const QSet< unsigned int > &sessions) {
	bool changed = false;
	for (auto it = m_participants.begin(); it != m_participants.end();) {
		if (sessions.contains(it.key())) {
			++it;
			continue;
		}
		if (m_focusedParticipant == it.value())
			m_focusedParticipant = nullptr;
		if (!m_stopping)
			fadeDepartingTile(it.value());
		delete it.value();
		it = m_participants.erase(it);
		changed = true;
	}
	for (unsigned int session : sessions) {
		if (m_participants.contains(session))
			continue;
		auto *tile = new ParticipantTile(&m_sources);
		tile->setObjectName(QStringLiteral("participantTile"));
		tile->setFocusPolicy(Qt::StrongFocus);
		tile->setCursor(Qt::PointingHandCursor);
		tile->setCheckable(true);
		tile->installEventFilter(this);
		tile->setContextMenuPolicy(Qt::CustomContextMenu);
		connect(tile, &QToolButton::clicked, this, [this, tile](bool checked) {
			m_focusedParticipant = checked ? tile : nullptr;
			layoutRemoteVideos();
		});
		connect(tile, &QToolButton::customContextMenuRequested, this, [this, tile, session](QPoint pos) {
			emit participantMenuRequested(session, tile->mapToGlobal(pos));
		});
		tile->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
		m_participants.insert(session, tile);
		tile->show();
		changed = true;
	}
	if (!changed)
		return;
	layoutRemoteVideos();
	if (m_participants.isEmpty() && m_offers.isEmpty() && m_remoteVideos.isEmpty() && m_video.parentWidget()->isHidden()
		&& m_cameraStatus.parentWidget()->isHidden() && !isHidden())
		stop();
}

bool VideoPreview::setSpeechLevel(unsigned int session, float level) {
	if (auto *tile = static_cast< ParticipantTile * >(m_participants.value(session))) {
		const float target = qBound(0.0f, level, 1.0f);
		const float next = tile->level + (target - tile->level) * (target > tile->level ? 0.34f : 0.12f);
		if (target > 0 || tile->level > 0) {
			tile->level = next < 0.01f ? 0 : next;
			for (auto &wave : tile->waves)
				wave.advance(tile->level);
			tile->update();
		}
		return tile->level > 0;
	}
	return false;
}

void VideoPreview::updateParticipant(unsigned int session, const QString &name, const QIcon &avatar,
									 const QIcon &status, const QString &description) {
	if (auto *tile = static_cast< ParticipantTile * >(m_participants.value(session))) {
		tile->status = status;
		tile->setAccessibleDescription(description);
		tile->update();
		tile->setText(name);
		tile->setAccessibleName(name);
		tile->setIcon(avatar);
	}
}

void VideoPreview::startAvailableStreams() {
	if (m_panelSuspended || m_gridFolded || m_stopping || isHidden())
		return;
	int remaining = m_tcpTransport ? 1 : VideoLimits::MaxSubscriptions;
	for (const auto &slot : m_offers) {
		if (slot.action->isChecked())
			--remaining;
	}
	for (const auto &slot : m_offers) {
		if (remaining <= 0)
			break;
		if (!slot.optedOut && slot.pause != PauseReason::Stalled && !slot.action->isChecked()) {
			slot.action->setChecked(true);
			--remaining;
		}
	}
}

void VideoPreview::showStreamOffers() {
	if ((m_offers.isEmpty() && m_participants.isEmpty()) || m_panelSuspended)
		return;
	// Let the announcement handler finish wiring the subscription before playback.
	if (!m_offers.isEmpty())
		QTimer::singleShot(0, this, &VideoPreview::startAvailableStreams);
	if (!isHidden())
		return;
	m_video.parentWidget()->hide();
	m_status.clear();
	m_status.hide();
	layoutRemoteVideos();
	show();
	emit previewVisible(true);
}

QWidget *VideoPreview::createVideoPane(VideoSurface *video, const QString &title, QAction *action, bool camera) {
	auto *pane = new QWidget(&m_sources);
	pane->setWindowTitle(title);
	pane->installEventFilter(this);
	auto *layout = new QGridLayout(pane);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(2);
	video->setParent(pane);
	video->setProperty("cameraFeed", camera);
	video->setMinimumSize(0, 0);
	video->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
	video->setCursor(Qt::PointingHandCursor);
	video->installEventFilter(this);
	auto *label = new StreamButton(pane);
	label->setAccessibleName(title);
	label->setText(tr("%1 — Waiting for video…").arg(title));
	connect(video->videoSink(), &QVideoSink::videoFrameChanged, label,
			[label, title, pane, resolution = QSize()](const QVideoFrame &frame) mutable {
				if (frame.isValid() && resolution != frame.size()) {
					resolution = frame.size();
					pane->setWindowTitle(QStringLiteral("%1 — %2 × %3").arg(title).arg(resolution.width()).arg(resolution.height()));
				}
				if (frame.isValid() != (label->text() == title))
					label->setText(frame.isValid() ? title : VideoPreview::tr("%1 — Waiting for video…").arg(title));
			});
	label->setToolTip(title + QLatin1Char('\n') + tr("Focus or return to grid"));
	label->setAutoRaise(true);
	label->setFocusPolicy(Qt::StrongFocus);
	label->installEventFilter(this);
	label->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
	connect(label, &QToolButton::clicked, this, [this, video]() {
		if (video->parentWidget()->isWindow())
			return;
		m_focusedVideo = m_focusedVideo == video ? nullptr : video;
		layoutRemoteVideos();
	});
	layout->addWidget(video, 0, 0);
	const auto tagStyle = QStringLiteral("QToolButton { background: rgba(16, 17, 26, 205); color: white;"
										 " border: none; border-radius: 5px; padding: 4px 7px; }"
										 "QToolButton:hover { background: rgba(40, 42, 56, 235); }");
	label->setStyleSheet(tagStyle);
	auto tagPalette = palette();
	tagPalette.setColor(QPalette::ButtonText, Qt::white);
	label->setIcon(controlIcon(camera ? ControlIcon::Camera : ControlIcon::Screen, tagPalette));
	label->setIconSize(QSize(16, 16));
	label->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
	auto *controls = new QHBoxLayout();
	controls->setContentsMargins(6, 0, 6, 6);
	controls->addWidget(label);
	controls->addStretch();
	controls->setSpacing(4);
	auto addButton = [&](const QString &name, const QString &tooltip, TileControl icon) {
		auto *button = new QToolButton(pane);
		button->setObjectName(name);
		button->setToolTip(tooltip);
		button->setAccessibleName(tooltip);
		button->setStyleSheet(tagStyle);
		button->setIcon(tileIcon(icon));
		button->setIconSize(QSize(16, 16));
		button->setFixedSize(28, 26);
		button->setCursor(Qt::PointingHandCursor);
		button->setFocusPolicy(Qt::StrongFocus);
		button->installEventFilter(this);
		controls->addWidget(button);
		return button;
	};
	if (action) {
		if (!camera)
			addButton(QStringLiteral("screenSound"), tr("Stream volume"), TileControl::Sound)->hide();
		auto *hide = addButton(QStringLiteral("hideStream"), tr("Hide stream"), TileControl::Hide);
		connect(hide, &QToolButton::clicked, action, [action]() { action->setChecked(false); });
	}
	auto *pop = addButton(QStringLiteral("popOut"), tr("Open in new window"), TileControl::PopOut);
	connect(pop, &QToolButton::clicked, this, [this, video]() { toggleWindow(video); });
	auto *full = addButton(QStringLiteral("fullscreen"), tr("Toggle fullscreen"), TileControl::Fullscreen);
	full->hide();
	auto toggleFull = [pane]() {
		if (pane->isFullScreen())
			pane->showNormal();
		else
			pane->showFullScreen();
	};
	connect(full, &QToolButton::clicked, pane, toggleFull);
	layout->addLayout(controls, 0, 0, Qt::AlignBottom);
	return pane;
}

VideoSurface *VideoPreview::addRemoteVideo(const QString &title, QAction *action, bool camera) {
	if (!m_grid.isHidden())
		stop();
	auto *video = new VideoSurface(nullptr, true);
	auto *pane = createVideoPane(video, title, action, camera);
	m_remoteVideos.append(video);
	for (auto &slot : m_offers) {
		if (slot.action == action) {
			slot.video = video;
			break;
		}
	}
	if (isHidden()) {
		m_status.clear();
		m_status.hide();
		m_video.parentWidget()->hide();
		show();
		emit previewVisible(true);
	}
	pane->show();
	layoutRemoteVideos();
	return video;
}

void VideoPreview::toggleWindow(VideoSurface *video) {
	auto *pane = video->parentWidget();
	stopTileMotion(pane);
	const bool detach = !pane->isWindow();
	if (m_focusedVideo == video)
		m_focusedVideo = nullptr;
	if (detach) {
		pane->setParent(this, Qt::Window);
		pane->setMinimumWidth(0);
		pane->setMaximumWidth(QWIDGETSIZE_MAX);
		pane->resize(880, 495);
	} else {
		pane->setParent(&m_sources, Qt::Widget);
	}
	auto *pop = pane->findChild< QToolButton * >(QStringLiteral("popOut"));
	pop->setIcon(tileIcon(detach ? TileControl::Restore : TileControl::PopOut));
	pop->setToolTip(detach ? tr("Return to grid") : tr("Open in new window"));
	pop->setAccessibleName(pop->toolTip());
	pane->findChild< QToolButton * >(QStringLiteral("fullscreen"))->setVisible(detach);
	pane->show();
	layoutRemoteVideos();
	if (!detach && (m_panelSuspended || m_gridFolded))
		m_playbackGrace.start();
}

bool VideoPreview::eventFilter(QObject *object, QEvent *event) {
	if (object == &m_sources) {
		if (event->type() == QEvent::Paint && !m_sources.property("gridReady").toBool())
			m_sources.setProperty("gridReady", true);
		else if (event->type() == QEvent::Hide)
			m_sources.setProperty("gridReady", false);
	}
	if (event->type() == QEvent::ToolTip) {
		auto *tile = qobject_cast< QToolButton * >(object);
		if (tile && tile->objectName() == QStringLiteral("participantTile")) {
			emit participantHovered(m_participants.key(tile), tile, static_cast< QHelpEvent * >(event)->globalPos());
			return true;
		}
	}
	if (event->type() == QEvent::KeyPress) {
		auto *pane = qobject_cast< QWidget * >(object);
		auto *key = static_cast< QKeyEvent * >(event);
		if (pane && pane->isWindow() && !key->isAutoRepeat()) {
			if (key->key() == Qt::Key_Escape && pane->isFullScreen()) {
				pane->showNormal();
				return true;
			}
			if (key->key() == Qt::Key_F11) {
				pane->findChild< QToolButton * >(QStringLiteral("fullscreen"))->click();
				return true;
			}
		}
	}
	if (event->type() == QEvent::Close) {
		auto videos = m_remoteVideos;
		videos << &m_video << &m_cameraVideo;
		for (auto *video : videos) {
			if (video->parentWidget() == object && video->parentWidget()->isWindow()) {
				event->ignore();
				toggleWindow(video);
				return true;
			}
		}
	}
	if (object == m_scroll.viewport() && event->type() == QEvent::Resize)
		QTimer::singleShot(0, this, &VideoPreview::layoutRemoteVideos);
	if (event->type() == QEvent::MouseButtonRelease
		&& static_cast< QMouseEvent * >(event)->button() == Qt::LeftButton) {
		auto *video = qobject_cast< VideoSurface * >(object);
		if (video && !video->parentWidget()->isWindow() && (video == &m_video || video == &m_cameraVideo
					  || m_remoteVideos.contains(video))) {
			m_focusedVideo = m_focusedVideo == video ? nullptr : video;
			layoutRemoteVideos();
			return true;
		}
	}
	return QWidget::eventFilter(object, event);
}

void VideoPreview::layoutRemoteVideos() {
	const bool animate = !m_stopping && !m_panelSuspended && !m_gridFolded && m_sources.isVisible()
						 && m_sources.property("gridReady").toBool() && style()->styleHint(QStyle::SH_Widget_Animate);
	QHash<QWidget *, QRect> previous;
	while (auto *item = m_sourceLayout.takeAt(0)) {
		auto *tile = item->widget();
		const auto current = stopTileMotion(tile);
		if (animate && tile->isVisible() && !tile->isWindow())
			previous.insert(tile, current);
		delete item;
	}
	for (int row = 0; row < m_sourceLayout.rowCount(); ++row) {
		m_sourceLayout.setRowStretch(row, 0);
		m_sourceLayout.setRowMinimumHeight(row, 0);
	}
	for (int column = 0; column < m_sourceLayout.columnCount(); ++column)
		m_sourceLayout.setColumnStretch(column, 0);
	auto feeds = m_remoteVideos;
	for (const auto &slot : m_offers)
		feeds.removeOne(slot.video);
	if (!m_video.parentWidget()->isHidden())
		feeds.prepend(&m_video);
	if (!m_cameraStatus.parentWidget()->isHidden())
		feeds.prepend(&m_cameraVideo);
	if (m_focusedVideo != &m_cameraVideo && m_focusedVideo != &m_video && !m_remoteVideos.contains(m_focusedVideo))
		m_focusedVideo = nullptr;
	if (m_focusedVideo && (m_focusedVideo->parentWidget()->isHidden() || m_focusedVideo->parentWidget()->isWindow()))
		m_focusedVideo = nullptr;
	int count = static_cast< int >(feeds.size() + m_offers.size() + m_participants.size());
	for (auto *video : { &m_video, &m_cameraVideo }) {
		if (video->parentWidget()->isWindow() && !video->parentWidget()->isHidden())
			--count;
	}
	for (auto *video : m_remoteVideos) {
		if (video->parentWidget()->isWindow())
			--count;
	}
	for (auto *video : m_remoteVideos) {
		const bool fill = count > 1 && !video->parentWidget()->isWindow() && video != m_focusedVideo && video->property("cameraFeed").toBool();
		video->setAspectRatioMode(fill ? Qt::KeepAspectRatioByExpanding : Qt::KeepAspectRatio);
	}
	m_scroll.setVisible(count > 0);
	auto pane = [](VideoSurface *video) { return video->parentWidget(); };
	// Maximize visible 16:9 tiles, stacking feeds in tall windows. Overflow
	// vertically only when fitting all rows would make controls unreadable.
	const int gap = m_sourceLayout.spacing();
	const int w = qMax(1, m_scroll.viewport()->width());
	const int h = qMax(1, m_scroll.viewport()->height());
	int columns = qMax(1, (w + gap) / (170 + gap));
	m_sourceLayout.setContentsMargins(0, 0, 0, 0);
	QWidget *focused = m_focusedVideo ? pane(m_focusedVideo) : m_focusedParticipant;
	if (!focused && count > 0) {
		int bestWidth = 0;
		const int limit = qBound(1, (w + gap) / (138 + gap), count);
		for (int n = 1; n <= limit; ++n) {
			const int rows = (count + n - 1) / n;
			const int cell = qMin((w + gap) / n - gap, ((h + gap) / rows - gap) * 16 / 9);
			if (cell > bestWidth) {
				columns = n;
				bestWidth = cell;
			}
		}
		if (bestWidth < 138) {
			columns = limit;
			bestWidth = (w + gap) / columns - gap;
		}
		const int rows = (count + columns - 1) / columns;
		const int x = qMax(0, w - columns * (bestWidth + gap) + gap);
		const int y = qMax(0, h - rows * (bestWidth * 9 / 16 + gap) + gap);
		m_sourceLayout.setContentsMargins(x / 2, y / 2, x - x / 2, y - y / 2);
		for (int row = 0; row < rows; ++row)
			m_sourceLayout.setRowMinimumHeight(row, bestWidth * 9 / 16);
	}
	for (int column = 0; column < columns; ++column)
		m_sourceLayout.setColumnStretch(column, 1);
	if (focused) {
		m_sourceLayout.addWidget(focused, 0, 0, 1, columns);
		focused->show();
		m_sourceLayout.setRowStretch(0, 3);
		m_sourceLayout.setRowMinimumHeight(0, 120);
		m_scroll.verticalScrollBar()->setValue(0);
	}
	int position = 0;
	auto place = [&](QWidget *widget) {
		if (widget->isWindow() || widget == focused)
			return;
		if (focused) {
			// Preserve each source's explicit visibility (also used to track local capture)
			// while keeping it out of the focused layout and keyboard navigation.
			if (widget->parentWidget() != &m_hiddenTiles) {
				const bool shown = !widget->isHidden();
				widget->setParent(&m_hiddenTiles);
				widget->setVisible(shown);
			}
			return;
		}
		const int row = position / columns;
		const bool visible = !widget->isHidden();
		m_sourceLayout.addWidget(widget, row, position % columns);
		if (visible)
			widget->show();
		m_sourceLayout.setRowStretch(row, 1);
		++position;
	};
	for (auto *video : feeds)
		place(pane(video));
	for (const auto &slot : m_offers)
		place(slot.video ? pane(slot.video) : slot.offer);
	for (auto *tile : m_participants)
		place(tile);

	if (!animate)
		return;
	// Let Qt compute the final cells once. When another update arrives mid-move,
	// the next transition starts at the current on-screen positions.
	m_sourceLayout.activate();
	const QRect viewport(-m_sources.pos(), m_scroll.viewport()->size());
	for (int i = 0; i < m_sourceLayout.count(); ++i) {
		auto *tile = m_sourceLayout.itemAt(i)->widget();
		const QRect target = tile->geometry();
		const QRect from = previous.value(tile);
		if (!tile->isVisible() || (!viewport.intersects(target) && !viewport.intersects(from)))
			continue;
		if (from.isEmpty()) {
			if (!tile->graphicsEffect())
				fadeTile(tile, true);
		} else if (from != target) {
			auto *motion = new QPropertyAnimation(tile, "geometry", tile);
			motion->setObjectName(QStringLiteral("gridMove"));
			motion->setStartValue(from);
			motion->setEndValue(target);
			motion->setDuration(210);
			motion->setEasingCurve(QEasingCurve::OutCubic);
			motion->start(QAbstractAnimation::DeleteWhenStopped);
		}
	}
}

void VideoPreview::removeRemoteVideo(VideoSurface *video) {
	if (!m_remoteVideos.removeOne(video))
		return;
	if (video == m_focusedVideo)
		m_focusedVideo = nullptr;
	for (auto &slot : m_offers) {
		if (slot.video == video)
			slot.video = nullptr;
	}
	auto *pane = video->parentWidget();
	if (!m_stopping)
		fadeDepartingTile(pane);
	video->videoSink()->setVideoFrame(QVideoFrame());
	pane->hide();
	pane->deleteLater();
	layoutRemoteVideos();
	if (m_participants.isEmpty() && m_remoteVideos.isEmpty() && m_offers.isEmpty()) {
		if (!m_stopping && m_video.parentWidget()->isHidden() && m_cameraStatus.parentWidget()->isHidden())
			stop();
	}
}

void VideoPreview::stopSharing() {
	if (m_displayShare.awaitingFrame || m_session.screenCapture() || m_session.windowCapture()
		|| (m_displayShare.action && m_displayShare.action->isChecked())) {
		stopDisplay();
		m_video.parentWidget()->hide();
		m_status.clear();
		m_status.hide();
	}
	if (m_cameraShare.awaitingFrame || m_cameraSession.camera() || (m_cameraShare.action && m_cameraShare.action->isChecked())) {
		stopCamera();
		m_cameraStatus.parentWidget()->hide();
	}
	finishStoppingCapture();
}

void VideoPreview::finishStoppingCapture() {
	layoutRemoteVideos();
	if (m_remoteVideos.isEmpty() && ((m_offers.isEmpty() && m_participants.isEmpty()) || m_panelSuspended)
		&& m_video.parentWidget()->isHidden() && m_cameraStatus.parentWidget()->isHidden())
		stop();
}

void VideoPreview::stop() {
	if (m_stopping) {
		return;
	}
	m_stopping = true;
	m_error.hide();
	m_playbackGrace.stop();
	emit remotePlaybackStopped();
	while (!m_remoteVideos.isEmpty())
		removeRemoteVideo(m_remoteVideos.last());
	stopCamera();
	m_cameraStatus.parentWidget()->hide();
	stopDisplay();
	hide();
	setMinimumHeight(160);
	m_grid.hide();
	m_video.parentWidget()->show();
	layoutRemoteVideos();
	m_stopping = false;
	emit previewVisible(false);
}

bool VideoPreview::isSharing() const {
	return (m_cameraShare.action && m_cameraShare.action->isChecked())
		   || (m_displayShare.action && m_displayShare.action->isChecked());
}

void VideoPreview::setGridFolded(bool folded) {
	if (m_gridFolded == folded)
		return;
	m_gridFolded = folded;
	if (folded) {
		m_playbackGrace.start();
	} else if (!m_panelSuspended) {
		m_playbackGrace.stop();
		showStreamOffers();
	}
}

void VideoPreview::setPanelSuspended(bool suspended) {
	if (suspended == m_panelSuspended)
		return;
	m_panelSuspended = suspended;
	if (suspended)
		++m_generation;
	if (!suspended) {
		m_playbackGrace.stop();
		if (isSharing() || !m_remoteVideos.isEmpty())
			show();
		return;
	}
	if (m_remoteVideos.isEmpty() && !isSharing()) {
		if (!isHidden())
			stop();
		return;
	}
	if (!m_remoteVideos.isEmpty())
		m_playbackGrace.start();
	if (!m_cameraShare.action || !m_cameraShare.action->isChecked()) {
		stopCamera();
		m_cameraStatus.parentWidget()->hide();
	}
	if (!m_displayShare.action || !m_displayShare.action->isChecked()) {
		stopDisplay();
		m_video.parentWidget()->hide();
	}
	layoutRemoteVideos();
	hide();
}

void VideoPreview::resizeEvent(QResizeEvent *event) {
	QWidget::resizeEvent(event);
	if (event->size() != event->oldSize()) {
		layoutRemoteVideos();
		if (!m_grid.isHidden())
			layoutTiles(m_focused);
	}
}

void VideoPreview::hideEvent(QHideEvent *event) {
	QWidget::hideEvent(event);
	if (!m_panelSuspended || (!isSharing() && !m_playbackGrace.isActive()))
		stop();
}

bool VideoPreview::pauseStalledVideo(VideoSurface *video) {
	// Keep the selected feed and independent windows trying to reconnect.
	if (!video || video == m_focusedVideo || video->parentWidget()->isWindow() || m_remoteVideos.size() < 2)
		return false;
	for (auto &slot : m_offers) {
		if (slot.video == video && slot.action->isChecked()) {
			slot.pause = PauseReason::Stalled;
			slot.action->setChecked(false);
			return true;
		}
	}
	return false;
}

void VideoPreview::limitTcpPlayback(QAction *selected) {
	for (auto &slot : m_offers) {
		if (slot.action != selected && slot.action->isChecked()) {
			slot.pause = PauseReason::TcpLimit;
			slot.action->setChecked(false);
		}
	}
}

void VideoPreview::setTcpTransport(bool tcp) {
	if (m_tcpTransport != tcp) {
		m_tcpTransport = tcp;
		emit transportChanged(true, tcp || m_cameraShare.tcpViewer);
		emit transportChanged(false, tcp || m_displayShare.tcpViewer);
		if (tcp) {
			QAction *selected = nullptr;
			for (const auto &slot : m_offers) {
				if (slot.action->isChecked() && (!selected || (m_focusedVideo && slot.video == m_focusedVideo)))
					selected = slot.action;
			}
			limitTcpPlayback(selected);
		} else {
			for (auto &slot : m_offers) {
				if (slot.pause == PauseReason::TcpLimit) {
					static_cast< StreamOffer * >(slot.offer)->pauseCaption.clear();
					slot.offer->update();
					slot.pause = PauseReason::None;
					slot.offer->setText(tr("Watch %1").arg(streamTitle(slot.action)));
					slot.offer->setToolTip(slot.offer->text());
					slot.offer->setAccessibleName(slot.offer->text());
				}
			}
		}
		QTimer::singleShot(0, this, &VideoPreview::startAvailableStreams);
	}
}

void VideoPreview::setDestination(unsigned int channel, const QString &name) {
	if (m_channel != channel) {
		++m_generation;
		if (isSharing() || m_cameraShare.awaitingFrame || m_displayShare.awaitingFrame || m_session.screenCapture() || m_session.windowCapture() || m_cameraSession.camera())
			stopSharing();
	}
	m_channel = channel;
	m_channelName = name;
	if (m_sharingAvailable)
		setAccessibleName(tr("Channel · %1").arg(name));
}

void VideoPreview::refreshShareIcons() {
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (share->control)
			updateShareControl(*share);
	}
}

void VideoPreview::updateShareControl(Publication &share) {
	const bool camera = &share == &m_cameraShare;
	const bool active = share.awaitingFrame || share.action->isChecked();
	share.control->setText(active ? (camera ? tr("Stop camera sharing") : tr("Stop screen sharing"))
								 : (camera ? tr("Share camera") : tr("Share screen")));
	// These actions appear in menus and the sidebar, outside the video surface.
	auto colors = palette();
	colors.setColor(QPalette::ButtonText, SkinColors::icon);
	share.control->setIcon(controlIcon(camera ? ControlIcon::Camera : ControlIcon::Screen, colors, active));
	share.control->setChecked(active);
	if (!active)
		share.control->setToolTip(share.control->text());
}

void VideoPreview::setSharingAvailable(bool available) {
	m_sharingAvailable = available;
	if (!available && (isSharing() || m_cameraShare.awaitingFrame || m_displayShare.awaitingFrame))
		stopSharing();
	if (available) {
		setAccessibleName(tr("Channel · %1").arg(m_channelName));
	} else {
		setAccessibleName(tr("Video unavailable"));
	}
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (!share->action)
			continue;
		share->control->setVisible(available);
		auto *sink = share == &m_cameraShare ? m_cameraVideo.videoSink() : m_video.videoSink();
		share->action->setEnabled(sink->videoFrame().isValid());
	}
}

void VideoPreview::rejectShare(std::uint32_t request, const QString &reason) {
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (!request || share->request != request || share->stream)
			continue;
		const auto error = reason.isEmpty() ? tr("Sharing unavailable. Check server permissions.") : reason;
		if (share == &m_cameraShare)
			showCameraError(error);
		else
			showError(error);
		return;
	}
}

void VideoPreview::acknowledgeShare(std::uint32_t request, std::uint32_t stream) {
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (request && share->request == request && !share->stream) {
			share->stream = stream;
			updateViewers(stream, 0, false);
			return;
		}
	}
	// The user stopped while the request was in flight.
	emit publishStopped(stream);
}

void VideoPreview::updateViewers(std::uint32_t stream, unsigned int count, bool keyframe, bool tcpViewer) {
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (!stream || share->stream != stream)
			continue;
		const bool camera = share == &m_cameraShare;
		const bool refresh = keyframe || !count || !share->viewers;
		share->viewers = count;
		if (share->tcpViewer != tcpViewer) {
			share->tcpViewer = tcpViewer;
			emit transportChanged(camera, m_tcpTransport || tcpViewer);
		}
		(camera ? m_cameraStatus : m_status).hide();
		share->control->setToolTip(share->control->text() + QLatin1Char('\n') + tr("Live · %1 watching").arg(count));
		if (refresh)
			emit refreshPublication(camera, count != 0);
	}
}

void VideoPreview::recoverShare(unsigned int stream) {
	for (auto *share : { &m_displayShare, &m_cameraShare }) {
		if (stream && share->stream == stream && share->viewers) {
			emit publicationDropped(share == &m_cameraShare);
			return;
		}
	}
}

QString VideoPreview::endShare(std::uint32_t stream) {
	if (!stream)
		return {};
	QString notice;
	if (m_displayShare.stream == stream) {
		notice = tr("The server stopped your screen share.");
		m_displayShare.stream = 0;
		stopDisplay();
		m_video.parentWidget()->hide();
		m_status.clear();
		m_status.hide();
	} else if (m_cameraShare.stream == stream) {
		notice = tr("The server stopped your camera share.");
		m_cameraShare.stream = 0;
		stopCamera();
		m_cameraStatus.parentWidget()->hide();
	} else {
		return {};
	}
	finishStoppingCapture();
	return notice;
}

void VideoPreview::stopDisplay() {
	if (m_video.parentWidget()->isWindow())
		toggleWindow(&m_video);
	m_displayShare.awaitingFrame = false;
	if (m_displayShare.control)
		updateShareControl(m_displayShare);
	if (m_displayShare.action)
		m_displayShare.action->setChecked(false);
	if (auto *capture = m_session.screenCapture()) {
		// A cancelled portal request can still deliver callbacks. Retire its backend
		// before another share can attach, even if we never received a first frame.
		m_session.setScreenCapture(nullptr);
		capture->stop();
		if (capture == m_screen) {
			capture->deleteLater();
			m_screen = createScreenCapture();
		}
	}
	m_session.setWindowCapture(nullptr);
	m_window.stop();
	m_video.videoSink()->setVideoFrame(QVideoFrame());
}

void VideoPreview::showCameraError(const QString &message) {
	stopCamera();
	m_cameraStatus.parentWidget()->hide();
	m_error.setText(message);
	m_error.show();
	layoutRemoteVideos();
}

void VideoPreview::showError(const QString &message) {
	if (!m_grid.isHidden())
		stop();
	stopDisplay();
	m_video.parentWidget()->hide();
	m_status.clear();
	m_status.hide();
	layoutRemoteVideos();
	m_error.setText(message);
	m_error.show();
	show();
	emit previewVisible(true);
}

void VideoPreview::previewScreen() {
	if (m_panelSuspended || !m_sharingAvailable)
		return;
	// Wayland's portal owns source selection, including permission to capture it.
	if (QGuiApplication::platformName().startsWith(QLatin1String("wayland"))) {
		beginPreview(tr("Screen or window"));
		auto *capture = m_screen;
		m_session.setScreenCapture(capture);
		// Let the share menu release its input grab before opening the desktop picker.
		QTimer::singleShot(0, capture, [this, capture]() {
			if (m_session.screenCapture() == capture)
				capture->start();
		});
		QTimer::singleShot(60000, capture, [this, capture]() {
			if (m_session.screenCapture() == capture && m_displayShare.awaitingFrame)
				showError(tr("Screen sharing timed out. Please try again."));
		});
		return;
	}
	QList< QPointer< QScreen > > screens;
	QStringList sources;
	for (QScreen *screen : QGuiApplication::screens()) {
		screens.append(screen);
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(screen->name()));
	}
	if (sources.isEmpty()) {
		showError(tr("No screens are available."));
		return;
	}
	const auto selection = m_generation;
	const auto windows = QWindowCapture::capturableWindows();
	for (const auto &window : windows)
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(window.description()));
	const int index = selectSource(*this, tr("Share screen"), sources);
	if (index < 0 || selection != m_generation || m_panelSuspended) {
		return;
	}
	if (index >= screens.size()) {
		beginPreview(sources[index]);
		m_window.setWindow(windows[index - screens.size()]);
		m_session.setWindowCapture(&m_window);
		m_window.start();
		return;
	}
	if (!screens[index]) {
		showError(tr("The selected screen was disconnected."));
		return;
	}
	beginPreview(sources[index]);
	m_screen->setScreen(screens[index]);
	m_session.setScreenCapture(m_screen);
	m_screen->start();
}

void VideoPreview::stopCamera() {
	if (m_cameraVideo.parentWidget()->isWindow())
		toggleWindow(&m_cameraVideo);
	m_cameraShare.awaitingFrame = false;
	if (m_cameraShare.control)
		updateShareControl(m_cameraShare);
	if (m_cameraShare.action)
		m_cameraShare.action->setChecked(false);
	++m_generation;
	m_cameraSession.setCamera(nullptr);
	m_camera.stop();
	m_cameraVideo.videoSink()->setVideoFrame(QVideoFrame());
}

void VideoPreview::previewCamera() {
	if (m_panelSuspended || !m_sharingAvailable)
		return;
	const QList< QCameraDevice > cameras = QMediaDevices::videoInputs();
	QStringList sources;
	for (const QCameraDevice &camera : cameras) {
		sources.append(tr("%1: %2").arg(sources.size() + 1).arg(camera.description()));
	}
	if (sources.isEmpty()) {
		QMessageBox::information(this, tr("Share camera"), tr("No cameras are available."));
		return;
	}
	const auto selection = m_generation;
	const int index = selectSource(*this, tr("Share camera"), sources);
	if (index < 0 || selection != m_generation || m_panelSuspended) {
		return;
	}
	if (!m_grid.isHidden() || isHidden()) {
		stop();
		m_video.parentWidget()->hide();
		m_status.clear();
		m_status.hide();
	}
	stopCamera();
	m_cameraStatus.show();
	m_cameraStatus.setText(sources[index]);
	m_cameraShare.awaitingFrame = m_sharingAvailable;
	if (m_cameraShare.control)
		updateShareControl(m_cameraShare);
	m_cameraStatus.parentWidget()->show();
	layoutRemoteVideos();
	show();
	emit previewVisible(true);
	const std::uint64_t generation = m_generation;
	const QCameraDevice camera = cameras[index];
	QCoreApplication::instance()->requestPermission(QCameraPermission(), this,
		[this, generation, camera](const QPermission &permission) {
			if (generation != m_generation || isHidden() || m_panelSuspended)
				return;
			if (permission.status() != Qt::PermissionStatus::Granted) {
				showCameraError(tr("Camera permission was denied."));
				return;
			}
			if (!QMediaDevices::videoInputs().contains(camera)) {
				showCameraError(tr("The selected camera was disconnected."));
				return;
			}
			m_camera.setCameraDevice(camera);
			m_cameraSession.setCamera(&m_camera);
			m_camera.start();
		});
}
