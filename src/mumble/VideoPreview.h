// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_VIDEOPREVIEW_H_
#define MUMBLE_MUMBLE_VIDEOPREVIEW_H_

#include <QCamera>
#include <QGridLayout>
#include <QLabel>
#include <QList>
#include <QMap>
#include <QSet>
#include <QMediaCaptureSession>
#include <QScreenCapture>
#include <QScrollArea>
#include <QAction>
#include <QTimer>
#include <QVBoxLayout>
#include <QVideoSink>
#include <QFutureWatcher>
#include <QImage>
#include <QWidget>
#include <QWindowCapture>

#include <cstdint>

class QPushButton;
class QToolButton;

class VideoSurface : public QWidget {
	Q_OBJECT
public:
	explicit VideoSurface(QWidget *parent, bool remote = false);
	QVideoSink *videoSink() { return &m_sink; }
	Qt::AspectRatioMode aspectRatioMode() const { return m_aspect; }
	void setAspectRatioMode(Qt::AspectRatioMode mode);
	QImage thumbnail() const;

protected:
	void paintEvent(QPaintEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;
	void showEvent(QShowEvent *event) override;

private:
	void renderLatest();
	QVideoSink m_sink;
	QFutureWatcher< QImage > m_conversion;
	QTimer m_refresh;
	QImage m_image;
	Qt::AspectRatioMode m_aspect = Qt::KeepAspectRatio;
	bool m_pending = false;
	bool m_discardResult = false;
};

class VideoPreview : public QWidget {
	Q_OBJECT
public:
	enum class ControlIcon { Camera, Screen };
	static QIcon controlIcon(ControlIcon type, const QPalette &palette, bool stopping = false);
	explicit VideoPreview(QWidget *parent = nullptr);
	~VideoPreview() override;
	void previewScreen();
	std::uint32_t displayStream() const { return m_displayShare.stream; }
	QAction *screenAction() const { return m_displayShare.control; }
	QAction *cameraAction() const { return m_cameraShare.control; }
	void previewCamera();
	void showGridDemo();
	void refreshShareIcons();
	void setSharingAvailable(bool available);
	void setTcpTransport(bool tcp);
	void setDestination(unsigned int channel, const QString &name);
	void rejectShare(std::uint32_t request, const QString &reason = {});
	void acknowledgeShare(std::uint32_t request, std::uint32_t stream);
	void recoverShare(unsigned int stream);
	QString endShare(std::uint32_t stream);
	void updateViewers(std::uint32_t stream, unsigned int count, bool keyframe, bool tcpViewer = false);
	VideoSurface *addRemoteVideo(const QString &title, QAction *action = nullptr, bool camera = false);
	void addStreamOffer(QAction *action, bool camera = true, const QByteArray &preview = {});
	void showStreamOffers();
	bool pauseStalledVideo(VideoSurface *video);
	bool setSpeechLevel(unsigned int session, float level);
	void setParticipants(const QSet< unsigned int > &sessions);
	bool hasParticipant(unsigned int session) const { return m_participants.contains(session); }
	void updateParticipant(unsigned int session, const QString &name, const QIcon &avatar, const QIcon &status = {},
						   const QString &description = {});
	void removeRemoteVideo(VideoSurface *video);
	void stopSharing();
	void stop();
	void setPanelSuspended(bool suspended);
	void setGridFolded(bool folded);
	bool isSharing() const;

signals:
	void participantHovered(unsigned int session, QWidget *tile, QPoint globalPosition);
	void participantMenuRequested(unsigned int session, QPoint globalPosition);
	void previewVisible(bool visible);
	void sourceRequested();
	void remotePlaybackStopped();
	void sharingChanged(bool sharing);
	void refreshPublication(bool camera, bool active);
	void publicationDropped(bool camera);
	void transportChanged(bool camera, bool tcp);
	void publishRequested(bool camera, QSize size, unsigned int request, unsigned int channel, QByteArray preview);
	void publishStopped(unsigned int stream);
	void encodedFrame(unsigned int stream, quint64 number, bool keyframe, QByteArray bytes);

protected:
	void hideEvent(QHideEvent *event) override;
	void resizeEvent(QResizeEvent *event) override;

private:
	void layoutTiles(QPushButton *focused);
	QWidget *createVideoPane(VideoSurface *video, const QString &title, QAction *action, bool camera);
	void layoutRemoteVideos();
	void limitTcpPlayback(QAction *selected);
	void startAvailableStreams();
	void toggleWindow(VideoSurface *video);
	bool eventFilter(QObject *object, QEvent *event) override;
	void beginPreview(const QString &source);
	void showError(const QString &message);
	void showCameraError(const QString &message);
	void finishStoppingCapture();
	void stopCamera();
	void stopDisplay();

	QMediaCaptureSession m_session;
	QMediaCaptureSession m_cameraSession;
	QScreenCapture *createScreenCapture();
	QScreenCapture *m_screen;
	QWindowCapture m_window;
	QCamera m_camera;
	QScrollArea m_scroll;
	QWidget m_sources;
	QGridLayout m_sourceLayout;
	QWidget m_hiddenTiles;
	VideoSurface m_video;
	VideoSurface m_cameraVideo;
	QLabel m_cameraStatus;
	QLabel m_status;
	QLabel m_error;
	QString m_channelName;
	unsigned int m_channel = 0;
	bool m_sharingAvailable = false;
	bool m_tcpTransport = false;
	QList< VideoSurface * > m_remoteVideos;
	enum class PauseReason { None, TcpLimit, Stalled };
	struct StreamSlot {
		QAction *action;
		QToolButton *offer;
		VideoSurface *video = nullptr;
		PauseReason pause = PauseReason::None;
		bool optedOut = false;
	};
	QList< StreamSlot > m_offers;
	QMap< unsigned int, QToolButton * > m_participants;
	QToolButton *m_focusedParticipant = nullptr;
	VideoSurface *m_focusedVideo = nullptr;
	QWidget m_grid;
	QGridLayout m_gridLayout;
	QList< QPushButton * > m_tiles;
	QPushButton *m_focused = nullptr;
	QVBoxLayout m_layout;
	std::uint64_t m_generation = 0;
	struct Publication {
		QAction *action = nullptr;
		QAction *control = nullptr;
		bool awaitingFrame = false;
		std::uint32_t request = 0;
		std::uint32_t stream = 0;
		quint64 number = 0;
		unsigned int viewers = 0;
		bool tcpViewer = false;
		QSize size;
		QString previewText;
	};
	void updateShareControl(Publication &share);
	Publication m_displayShare;
	Publication m_cameraShare;
	std::uint32_t m_nextRequest = 1;
	QTimer m_playbackGrace;
	bool m_panelSuspended = false;
	bool m_gridFolded = false;
	bool m_stopping            = false;
};

#endif // MUMBLE_MUMBLE_VIDEOPREVIEW_H_
