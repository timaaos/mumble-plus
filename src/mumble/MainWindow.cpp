// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "MainWindow.h"
#include "ChatImages.h"
#include "LocalProfiles.h"
#include "MenuMotion.h"
#include "PanelStyle.h"
#include "ProfileArchive.h"
#include "WidgetMotion.h"
#include <QUuid>
#include <QVariantAnimation>

#include "ACL.h"
#include "ACLEditor.h"
#include "About.h"
#include "AudioInput.h"
#include "AudioStats.h"
#include "AudioWizard.h"
#include "BanEditor.h"
#include "Cert.h"
#include "Channel.h"
#include "Avatar.h"
#include "ChannelSidebar.h"
#include "ConnectDialog.h"
#include <QStackedWidget>
#include "Connection.h"
#include "Database.h"
#include "DeveloperConsole.h"
#include "Log.h"
#include "MumbleConstants.h"
#include "NetworkConfig.h"
#include "GlobalShortcut.h"
#include "GlobalShortcutTypes.h"
#ifdef USE_OVERLAY
#	include "OverlayClient.h"
#endif
#include "../SignalCurry.h"
#include "ChannelListenerManager.h"
#include "FailedConnectionDialog.h"
#include "ListenerVolumeSlider.h"
#include "Markdown.h"
#include "MenuLabel.h"
#include "PTTButtonWidget.h"
#include "PluginManager.h"
#include "PositionalAudioViewer.h"
#include "QtWidgetUtils.h"
#include "RichTextEditor.h"
#include "Screen.h"
#include "SearchDialog.h"
#include "ServerHandler.h"
#include "ServerInformation.h"
#include "Settings.h"
#include "SvgIcon.h"
#include "TalkingUI.h"
#include "TitleBar.h"
#include "TextMessage.h"
#include "Themes.h"
#include "Tokens.h"
#include "User.h"
#include "UserEdit.h"
#include "UserInformation.h"
#include "UserLocalNicknameDialog.h"
#include "UserLocalVolumeSlider.h"
#include "UserModel.h"
#include "Utils.h"
#include "VersionCheck.h"
#include "ViewCert.h"
#include "VoiceRecorderDialog.h"
#ifdef USE_VIDEO
#	include "VideoPreview.h"
#	ifdef USE_VIDEO_CODEC
#		include "ScreenAudio.h"
#	endif
#	include <QtWidgets/QSplitter>
#	include <QtWidgets/QTabBar>
#	include "CompactDivider.h"
#	include <QtWidgets/QVBoxLayout>
#	include <QtWidgets/QToolButton>
#endif
#include "Global.h"

#ifdef Q_OS_WIN
#	include "TaskList.h"
#endif

#ifdef Q_OS_MACOS
#	include "AppNap.h"
#endif

#include "OutlineIcon.h"
#include "ProfileDialog.h"
#include "ProfileCard.h"
#include <QAccessible>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QtCore/QStandardPaths>
#include <QtCore/QUrlQuery>
#include <QtCore/QBuffer>
#include <QtGui/QClipboard>
#include <QtGui/QDesktopServices>
#include <QtGui/QImageReader>
#include <QtGui/QScreen>
#include <QtGui/QWindow>
#include <QtWidgets/QFileDialog>
#include <QtWidgets/QInputDialog>
#include <QtWidgets/QMessageBox>
#include <QtWidgets/QScrollBar>
#include <QtWidgets/QToolTip>
#include <QtWidgets/QWhatsThis>

#include "widgets/BanDialog.h"
#include "widgets/ResponsiveImageDialog.h"
#include "widgets/SemanticSlider.h"

#ifdef Q_OS_WIN
#	include <dbt.h>
#endif

#include <algorithm>
#include <optional>

#include "widgets/EventFilters.h"

using namespace mumble;

MessageBoxEvent::MessageBoxEvent(QString m) : QEvent(static_cast< QEvent::Type >(MB_QEVENT)) {
	msg = m;
}

OpenURLEvent::OpenURLEvent(QUrl u) : QEvent(static_cast< QEvent::Type >(OU_QEVENT)) {
	url = u;
}

MainWindow::MainWindow(QWidget *p)
	: QMainWindow(p), m_localVolumeLabel(make_qt_unique< MenuLabel >(tr("Local Volume Adjustment:"), this)),
	  m_userLocalVolumeSlider(make_qt_unique< UserLocalVolumeSlider >(this)),
	  m_listenerVolumeSlider(make_qt_unique< ListenerVolumeSlider >(this)) {
	SvgIcon::addSvgPixmapsToIcon(qiIconMuteSelf, QLatin1String("skin:muted_self.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiIconMuteServer, QLatin1String("skin:muted_server.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiIconMuteSuppressed, QLatin1String("skin:muted_suppressed.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiIconMutePushToMute, QLatin1String("skin:muted_pushtomute.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiIconDeafSelf, QLatin1String("skin:deafened_self.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiIconDeafServer, QLatin1String("skin:deafened_server.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiTalkingOff, QLatin1String("skin:talking_off.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiTalkingOn, QLatin1String("skin:talking_on.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiTalkingShout, QLatin1String("skin:talking_alt.svg"));
	SvgIcon::addSvgPixmapsToIcon(qiTalkingWhisper, QLatin1String("skin:talking_whisper.svg"));
	SvgIcon::addSvgPixmapsToIcon(m_iconInformation, QLatin1String("skin:Information_icon.svg"));

#ifdef Q_OS_MACOS
	if (QFile::exists(QLatin1String("skin:mumble.icns")))
		qiIcon.addFile(QLatin1String("skin:mumble.icns"));
	else
		SvgIcon::addSvgPixmapsToIcon(qiIcon, QLatin1String("skin:mumble.svg"));
#else
	{ SvgIcon::addSvgPixmapsToIcon(qiIcon, QLatin1String("skin:mumble.svg")); }

	// Set application icon except on MacOSX, where the window-icon
	// shown in the title-bar usually serves as a draggable version of the
	// current open document (i.e. you can copy the open document anywhere
	// simply by dragging this icon).
	qApp->setWindowIcon(qiIcon);

	// Set the icon on the MainWindow directly. This fixes the icon not
	// being set on the MainWindow in certain environments (Ex: GTK+).
	setWindowIcon(qiIcon);
#endif

#ifdef Q_OS_WIN
	uiNewHardware = 1;
#endif
	forceQuit     = false;
	restartOnQuit = false;

	Channel::add(ROOT_CHANNEL_ID, tr("Root"));

	aclEdit   = nullptr;
	banEdit   = nullptr;
	userEdit  = nullptr;
	tokenEdit = nullptr;

	voiceRecorderDialog = nullptr;

	qwPTTButtonWidget = nullptr;

	qtReconnect = new QTimer(this);
	qtReconnect->setInterval(10000);
	qtReconnect->setSingleShot(true);
	qtReconnect->setObjectName(QLatin1String("Reconnect"));

	qmUser     = new QMenu(tr("&User"), this);
	qmChannel  = new QMenu(tr("&Channel"), this);
	qmListener = new QMenu(tr("&Listener"), this);

	qmDeveloper = new QMenu(tr("&Developer"), this);

	qaEmpty = new QAction(tr("No action available..."), this);
	qaEmpty->setEnabled(false);

	createActions();
	new WidgetMotion::Buttons(this);
	new MenuMotion::Installer(this);
	setupUi(this);
	setupGui();
	connect(qmUser, SIGNAL(aboutToShow()), this, SLOT(qmUser_aboutToShow()));
	connect(qmChannel, SIGNAL(aboutToShow()), this, SLOT(qmChannel_aboutToShow()));
	connect(qmListener, SIGNAL(aboutToShow()), this, SLOT(qmListener_aboutToShow()));
	connect(qteChat, SIGNAL(entered(QString)), this, SLOT(sendChatbarText(QString)));
	connect(qteChat, &ChatbarTextEdit::ctrlEnterPressed, [this](const QString &msg) { sendChatbarText(msg, true); });
	connect(qteChat, SIGNAL(pastedImage(QString)), this, SLOT(sendChatbarMessage(QString)));
#ifdef Q_OS_MACOS
	// Use default preferences icon in the macOS menu bar
	qaConfigDialog->setIconVisibleInMenu(false);
#endif

	QObject::connect(qaServerAddToFavorites, &QAction::triggered, this, &MainWindow::addServerAsFavorite);

	QObject::connect(this, &MainWindow::transmissionModeChanged, this, &MainWindow::updateTransmitModeComboBox);

	// Explicitly add actions to mainwindow so their shortcuts are available
	// if only the main window is visible (e.g. Global::get(). minimal mode)
	addActions(findChildren< QAction * >());

	on_qmServer_aboutToShow();
	on_qmSelf_aboutToShow();
	qmChannel_aboutToShow();
	qmUser_aboutToShow();
	on_qmConfig_aboutToShow();

	qmDeveloper->addAction(qaDeveloperConsole);
	qmDeveloper->addAction(qaPositionalAudioViewer);

	setOnTop(Global::get().s.aotbAlwaysOnTop == Settings::OnTopAlways
			 || (Global::get().s.bMinimalView && Global::get().s.aotbAlwaysOnTop == Settings::OnTopInMinimal)
			 || (!Global::get().s.bMinimalView && Global::get().s.aotbAlwaysOnTop == Settings::OnTopInNormal));

	QObject::connect(this, &MainWindow::serverSynchronized, Global::get().pluginManager,
					 &PluginManager::on_serverSynchronized);

	// Set up initial client side talking state without the need for the user to do anything.
	// This will, for example, make sure the correct status tray icon is used on connect.
	QObject::connect(this, &MainWindow::serverSynchronized, this, &MainWindow::userStateChanged);

	QObject::connect(this, &MainWindow::channelStateChanged, this, &MainWindow::on_channelStateChanged);

	QAccessible::installFactory(AccessibleSlider::semanticSliderFactory);
}

// Loading a state that was stored by a different version of Qt can lead to a crash.
// This function calculates the state version based on Qt's version and MainWindow.ui's hash (provided through CMake).
// That way we also avoid potentially causing bugs/glitches when there are changes to MainWindow's widgets.
constexpr int MainWindow::stateVersion() {
	return MUMBLE_MAINWINDOW_UI_HASH ^ QT_VERSION;
}

void MainWindow::createActions() {
	gsPushTalk = new GlobalShortcut(this, GlobalShortcutType::PushToTalk, tr("Push-to-Talk", "Global Shortcut"));
	gsPushTalk->setObjectName(QLatin1String("PushToTalk"));
	gsPushTalk->qsToolTip   = tr("Push and hold this button to send voice.", "Global Shortcut");
	gsPushTalk->qsWhatsThis = tr(
		"This configures the push-to-talk button, and as long as you hold this button down, you will transmit voice.",
		"Global Shortcut");


	gsResetAudio =
		new GlobalShortcut(this, GlobalShortcutType::ResetAudio, tr("Reset Audio Processor", "Global Shortcut"));
	gsResetAudio->setObjectName(QLatin1String("ResetAudio"));

	gsMuteSelf = new GlobalShortcut(this, GlobalShortcutType::MuteSelf, tr("Mute Self", "Global Shortcut"), 0);
	gsMuteSelf->setObjectName(QLatin1String("gsMuteSelf"));
	gsMuteSelf->qsToolTip = tr("Set self-mute status.", "Global Shortcut");
	gsMuteSelf->qsWhatsThis =
		tr("This will set or toggle your muted status. If you turn this off, you will also disable self-deafen.",
		   "Global Shortcut");

	gsDeafSelf = new GlobalShortcut(this, GlobalShortcutType::DeafenSelf, tr("Deafen Self", "Global Shortcut"), 0);
	gsDeafSelf->setObjectName(QLatin1String("gsDeafSelf"));
	gsDeafSelf->qsToolTip = tr("Set self-deafen status.", "Global Shortcut");
	gsDeafSelf->qsWhatsThis =
		tr("This will set or toggle your deafened status. If you turn this on, you will also enable self-mute.",
		   "Global Shortcut");

	gsUnlink = new GlobalShortcut(this, GlobalShortcutType::UnlinkPlugin, tr("Unlink Plugin", "Global Shortcut"));
	gsUnlink->setObjectName(QLatin1String("UnlinkPlugin"));

	gsPushMute = new GlobalShortcut(this, GlobalShortcutType::PushToMute, tr("Push-to-Mute", "Global Shortcut"));
	gsPushMute->setObjectName(QLatin1String("PushToMute"));

	gsJoinChannel = new GlobalShortcut(this, GlobalShortcutType::JoinChannel, tr("Join Channel", "Global Shortcut"));
	gsJoinChannel->setObjectName(QLatin1String("MetaChannel"));
	gsJoinChannel->qsToolTip = tr("Use in conjunction with Whisper to.", "Global Shortcut");

	gsListenChannel =
		new GlobalShortcut(this, GlobalShortcutType::ListenToChannel, tr("Listen to Channel", "Global Shortcut"),
						   QVariant::fromValue(ChannelTarget()));
	gsListenChannel->setObjectName(QLatin1String("gsListenChannel"));
	gsListenChannel->qsToolTip = tr("Toggles listening to the given channel.", "Global Shortcut");

#ifdef USE_OVERLAY
	gsToggleOverlay =
		new GlobalShortcut(this, GlobalShortcutType::ToggleOverlay, tr("Toggle Overlay", "Global Shortcut"));
	gsToggleOverlay->setObjectName(QLatin1String("ToggleOverlay"));
	gsToggleOverlay->qsToolTip   = tr("Toggle state of in-game overlay.", "Global Shortcut");
	gsToggleOverlay->qsWhatsThis = tr("This will switch the states of the in-game overlay.", "Global Shortcut");

	connect(gsToggleOverlay, SIGNAL(down(QVariant)), Global::get().o, SLOT(toggleShow()));
#endif

	gsMinimal =
		new GlobalShortcut(this, GlobalShortcutType::ToggleMinimalView, tr("Toggle Minimal", "Global Shortcut"));
	gsMinimal->setObjectName(QLatin1String("ToggleMinimal"));

	gsVolumeUp = new GlobalShortcut(this, GlobalShortcutType::VolumeUp, tr("Volume Up (+10%)", "Global Shortcut"));
	gsVolumeUp->setObjectName(QLatin1String("VolumeUp"));

	gsVolumeDown =
		new GlobalShortcut(this, GlobalShortcutType::VolumeDown, tr("Volume Down (-10%)", "Global Shortcut"));
	gsVolumeDown->setObjectName(QLatin1String("VolumeDown"));

	gsWhisper = new GlobalShortcut(this, GlobalShortcutType::Whisper_Shout, tr("Whisper/Shout"),
								   QVariant::fromValue(ShortcutTarget()));
	gsWhisper->setObjectName(QLatin1String("gsWhisper"));

	gsLinkChannel = new GlobalShortcut(this, GlobalShortcutType::LinkChannel, tr("Link Channel", "Global Shortcut"));
	gsLinkChannel->setObjectName(QLatin1String("MetaLink"));
	gsLinkChannel->qsToolTip = tr("Use in conjunction with Whisper to.", "Global Shortcut");

	gsCycleTransmitMode =
		new GlobalShortcut(this, GlobalShortcutType::CycleTransmitMode, tr("Cycle Transmit Mode", "Global Shortcut"));
	gsCycleTransmitMode->setObjectName(QLatin1String("gsCycleTransmitMode"));

	gsToggleMainWindowVisibility = new GlobalShortcut(this, GlobalShortcutType::ToggleMainWindowVisibility,
													  tr("Hide/show main window", "Global Shortcut"));
	gsToggleMainWindowVisibility->setObjectName(QLatin1String("gsToggleMainWindowVisibility"));

	gsTransmitModePushToTalk = new GlobalShortcut(this, GlobalShortcutType::UsePushToTalk,
												  tr("Set Transmit Mode to Push-To-Talk", "Global Shortcut"));
	gsTransmitModePushToTalk->setObjectName(QLatin1String("gsTransmitModePushToTalk"));

	gsTransmitModeContinuous = new GlobalShortcut(this, GlobalShortcutType::UseContinous,
												  tr("Set Transmit Mode to Continuous", "Global Shortcut"));
	gsTransmitModeContinuous->setObjectName(QLatin1String("gsTransmitModeContinuous"));

	gsTransmitModeVAD =
		new GlobalShortcut(this, GlobalShortcutType::UseVAD, tr("Set Transmit Mode to VAD", "Global Shortcut"));
	gsTransmitModeVAD->setObjectName(QLatin1String("gsTransmitModeVAD"));

	gsSendTextMessage = new GlobalShortcut(this, GlobalShortcutType::SendTextMessage,
										   tr("Send Text Message", "Global Shortcut"), QVariant(QString()));
	gsSendTextMessage->setObjectName(QLatin1String("gsSendTextMessage"));

	gsSendClipboardTextMessage = new GlobalShortcut(this, GlobalShortcutType::SendTextMessageClipboard,
													tr("Send Clipboard Text Message", "Global Shortcut"));
	gsSendClipboardTextMessage->setObjectName(QLatin1String("gsSendClipboardTextMessage"));
	gsSendClipboardTextMessage->qsWhatsThis =
		tr("This will send your Clipboard content to the channel you are currently in.", "Global Shortcut");

	gsToggleTalkingUI =
		new GlobalShortcut(this, GlobalShortcutType::ToggleTalkingUI, tr("Toggle TalkingUI", "Global shortcut"));
	gsToggleTalkingUI->setObjectName(QLatin1String("gsToggleTalkingUI"));
	gsToggleTalkingUI->qsWhatsThis = tr("Toggles the visibility of the TalkingUI.", "Global Shortcut");

	gsToggleSearch =
		new GlobalShortcut(this, GlobalShortcutType::ToggleSearch, tr("Toggle search dialog", "Global Shortcut"));
	gsToggleSearch->setObjectName(QLatin1String("gsToggleSearch"));
	gsToggleSearch->qsWhatsThis =
		tr("This will open or close the search dialog depending on whether it is currently opened already");

	gsServerConnect =
		new GlobalShortcut(this, GlobalShortcutType::ServerConnect, tr("Connect to a server", "Global Shortcut"));
	gsServerConnect->setObjectName(QLatin1String("gsServerConnect"));
	gsServerConnect->qsWhatsThis = tr("This will open the server connection dialog", "Global Shortcut");

	gsServerDisconnect =
		new GlobalShortcut(this, GlobalShortcutType::ServerDisconnect, tr("Disconnect from server", "Global Shortcut"));
	gsServerDisconnect->setObjectName(QLatin1String("gsServerDisconnect"));
	gsServerDisconnect->qsWhatsThis = tr("This will disconnect you from the server", "Global Shortcut");

	gsServerInformation = new GlobalShortcut(this, GlobalShortcutType::ServerInformation,
											 tr("Open server information", "Global Shortcut"));
	gsServerInformation->setObjectName(QLatin1String("gsServerInformation"));
	gsServerInformation->qsWhatsThis = tr("This will show information about the server connection", "Global Shortcut");

	gsServerTokens =
		new GlobalShortcut(this, GlobalShortcutType::ServerTokens, tr("Open server tokens", "Global Shortcut"));
	gsServerTokens->setObjectName(QLatin1String("gsServerTokens"));
	gsServerTokens->qsWhatsThis = tr("This will open the server tokens dialog", "Global Shortcut");

	gsServerUserList =
		new GlobalShortcut(this, GlobalShortcutType::ServerUserList, tr("Open server user list", "Global Shortcut"));
	gsServerUserList->setObjectName(QLatin1String("gsServerUserList"));
	gsServerUserList->qsWhatsThis = tr("This will open the server user list dialog", "Global Shortcut");

	gsServerBanList =
		new GlobalShortcut(this, GlobalShortcutType::ServerBanList, tr("Open server ban list", "Global Shortcut"));
	gsServerBanList->setObjectName(QLatin1String("gsServerBanList"));
	gsServerBanList->qsWhatsThis = tr("This will open the server ban list dialog", "Global Shortcut");

	gsSelfPrioritySpeaker = new GlobalShortcut(this, GlobalShortcutType::SelfPrioritySpeaker,
											   tr("Toggle priority speaker", "Global Shortcut"));
	gsSelfPrioritySpeaker->setObjectName(QLatin1String("gsSelfPrioritySpeaker"));
	gsSelfPrioritySpeaker->qsWhatsThis = tr("This will enable/disable the priority speaker", "Global Shortcut");

	gsRecording =
		new GlobalShortcut(this, GlobalShortcutType::Recording, tr("Open recording dialog", "Global Shortcut"));
	gsRecording->setObjectName(QLatin1String("gsRecording"));
	gsRecording->qsWhatsThis = tr("This will open the recording dialog");

	gsSelfComment = new GlobalShortcut(this, GlobalShortcutType::SelfComment, tr("Change comment", "Global Shortcut"));
	gsSelfComment->setObjectName(QLatin1String("gsSelfComment"));
	gsSelfComment->qsWhatsThis = tr("This will open the change comment dialog");

	gsServerTexture =
		new GlobalShortcut(this, GlobalShortcutType::ServerTexture, tr("Change avatar", "Global Shortcut"));
	gsServerTexture->setObjectName(QLatin1String("gsServerTexture"));
	gsServerTexture->qsWhatsThis = tr("This will open your file explorer to change your avatar image on this server");

	gsServerTextureRemove =
		new GlobalShortcut(this, GlobalShortcutType::ServerTextureRemove, tr("Remove avatar", "Global Shortcut"));
	gsServerTextureRemove->setObjectName(QLatin1String("gsServerTextureRemove"));
	gsServerTextureRemove->qsWhatsThis = tr("This will reset your avatar on the server");

	gsSelfRegister =
		new GlobalShortcut(this, GlobalShortcutType::SelfRegister, tr("Register on the server", "Global Shortcut"));
	gsSelfRegister->setObjectName(QLatin1String("gsSelfRegister"));
	gsSelfRegister->qsWhatsThis = tr("This will register you on the server");

	gsAudioStats = new GlobalShortcut(this, GlobalShortcutType::AudioStats, tr("Audio statistics", "Global Shortcut"));
	gsAudioStats->setObjectName(QLatin1String("gsAudioStats"));
	gsAudioStats->qsWhatsThis = tr("This will open the audio statistics dialog");

	gsConfigDialog = new GlobalShortcut(this, GlobalShortcutType::ConfigDialog, tr("Open settings", "Global Shortcut"));
	gsConfigDialog->setObjectName(QLatin1String("gsConfigDialog"));
	gsConfigDialog->qsWhatsThis = tr("This will open the settings dialog");

	gsAudioWizard =
		new GlobalShortcut(this, GlobalShortcutType::AudioWizard, tr("Start audio wizard", "Global Shortcut"));
	gsAudioWizard->setObjectName(QLatin1String("gsAudioWizard"));
	gsAudioWizard->qsWhatsThis = tr("This will open the audio wizard dialog");

	gsConfigCert =
		new GlobalShortcut(this, GlobalShortcutType::ConfigCert, tr("Start certificate wizard", "Global Shortcut"));
	gsConfigCert->setObjectName(QLatin1String("gsConfigCert"));
	gsConfigCert->qsWhatsThis = tr("This will open the certificate wizard dialog");

	gsAudioTTS = new GlobalShortcut(this, GlobalShortcutType::AudioTTS, tr("Toggle text to speech", "Global Shortcut"));
	gsAudioTTS->setObjectName(QLatin1String("gsAudioTTS"));
	gsAudioTTS->qsWhatsThis = tr("This will enable/disable the text to speech");

	gsHelpAbout = new GlobalShortcut(this, GlobalShortcutType::HelpAbout, tr("Open about dialog", "Global Shortcut"));
	gsHelpAbout->setObjectName(QLatin1String("gsHelpAbout"));
	gsHelpAbout->qsWhatsThis = tr("This will open the about dialog");

	gsHelpAboutQt =
		new GlobalShortcut(this, GlobalShortcutType::HelpAboutQt, tr("Open about Qt dialog", "Global Shortcut"));
	gsHelpAboutQt->setObjectName(QLatin1String("gsHelpAboutQt"));
	gsHelpAboutQt->qsWhatsThis = tr("This will open the about Qt dialog");

	gsHelpVersionCheck =
		new GlobalShortcut(this, GlobalShortcutType::HelpVersionCheck, tr("Check for update", "Global Shortcut"));
	gsHelpVersionCheck->setObjectName(QLatin1String("gsHelpVersionCheck"));
	gsHelpVersionCheck->qsWhatsThis = tr("This will check if mumble is up to date");

	gsTogglePositionalAudio = new GlobalShortcut(this, GlobalShortcutType::TogglePositionalAudio,
												 tr("Toggle positional audio", "Global Shortcut"));
	gsTogglePositionalAudio->setObjectName("gsTogglePositionalAudio");
	gsTogglePositionalAudio->qsWhatsThis = tr("This will toggle positional audio on/off");

	gsMoveBack = new GlobalShortcut(this, GlobalShortcutType::MoveBack, tr("Move back", "Global shortcut"));
	gsMoveBack->setObjectName("gsMoveBack");
	gsMoveBack->qsWhatsThis = tr("This will move you back into your previous channel");

	gsCycleListenerAttenuationMode = new GlobalShortcut(this, GlobalShortcutType::CycleListenerAttenuationMode,
														tr("Cycle listener attenuation mode", "Global shortcut"));
	gsCycleListenerAttenuationMode->setObjectName("gsCycleListenerAttenuationMode");
	gsCycleListenerAttenuationMode->qsWhatsThis =
		tr("This will cycle through the different attenuation modes for channel listeners");

	gsListenerAttenuationUp = new GlobalShortcut(this, GlobalShortcutType::ListenerAttenuationUp,
												 tr("Listener attenuation up (+10%)", "Global shortcut"));
	gsListenerAttenuationUp->setObjectName("gsListenerAttenuationUp");
	gsListenerAttenuationUp->qsWhatsThis =
		tr("This increases the attenuation of channel listeners by 10 percents points");

	gsListenerAttenuationDown = new GlobalShortcut(this, GlobalShortcutType::ListenerAttenuationDown,
												   tr("Listener attenuation down (-10%)", "Global shortcut"));
	gsListenerAttenuationDown->setObjectName("gsListenerAttenuationDown");
	gsListenerAttenuationDown->qsWhatsThis =
		tr("This decreases the attenuation of channel listeners by 10 percents points");

	gsAdaptivePush = new GlobalShortcut(this, GlobalShortcutType::AdaptivePush, tr("Adaptive Push", "Global Shortcut"));
	gsAdaptivePush->setObjectName("gsAdaptivePush");
	gsAdaptivePush->qsToolTip = tr("When using the push-to-talk transmission mode, this will act as the push-to-talk "
								   "action. Otherwise, it will act as a push-to-mute action.",
								   "Global Shortcut");
}

void MainWindow::setupGui() {
	updateWindowTitle();
	takeCentralWidget();
	m_sidebar = std::make_unique< ChannelSidebar >(*qtvUsers, *qaAudioMute, *qaAudioDeaf, *qaConfigDialog, this);
	m_pages = new QStackedWidget(this);
	m_pages->addWidget(m_sidebar.get());
	setCentralWidget(m_pages);
	setAcceptDrops(true);
	m_titleBar = std::make_unique< TitleBar >(*this, *menubar);

#ifdef Q_OS_MACOS
	QMenu *qmWindow = new QMenu(tr("&Window"), this);
	menubar->insertMenu(qmHelp->menuAction(), qmWindow);
#	if QT_VERSION >= QT_VERSION_CHECK(6, 4, 0)
	qmWindow->addAction(tr("Minimize"), QKeySequence(tr("Ctrl+M")), this, &MainWindow::showMinimized);
#	else
	qmWindow->addAction(tr("Minimize"), this, SLOT(showMinimized()), QKeySequence(tr("Ctrl+M")));
#	endif

	qtvUsers->setAttribute(Qt::WA_MacShowFocusRect, false);
	qtvUsers->setAnimated(style()->styleHint(QStyle::SH_Widget_Animate));
	qtvUsers->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
	new WidgetMotion::ControlFeedback(qtvUsers->viewport(), qtvUsers);
	new WidgetMotion::WheelScroll(qtvUsers);
	new WidgetMotion::WheelScroll(qteLog);
	qteChat->setAttribute(Qt::WA_MacShowFocusRect, false);
	qteChat->setFrameShape(QFrame::NoFrame);
	new WidgetMotion::FocusLine(qteChat);
	qteLog->setFrameStyle(QFrame::NoFrame);
#endif

	LogDocument *ld = new LogDocument(qteLog);
	qteLog->setDocument(ld);

	qteLog->document()->setMaximumBlockCount(Global::get().s.iMaxLogBlocks);
	qteLog->document()->setDefaultStyleSheet(qApp->styleSheet());

#ifdef USE_VIDEO
	m_videoSplitter = std::make_unique< QSplitter >(Qt::Vertical, qdwLog);
	m_videoPreview  = std::make_unique< VideoPreview >(m_videoSplitter.get());
	m_videoSplitter->addWidget(m_videoPreview.get());
	m_videoSplitter->addWidget(qteLog);
	m_videoSplitter->setCollapsible(0, true);
	m_videoSplitter->setCollapsible(1, false);
	m_videoSplitter->setStretchFactor(0, 3);
	m_videoSplitter->setStretchFactor(1, 1);
	auto *content = new QWidget(qdwLog);
	auto *layout = new QVBoxLayout(content);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	m_contentTabs = new QTabBar(content);
	m_contentTabs->setDrawBase(false);
	m_contentTabs->setStyleSheet(PanelStyle::contentTabs(false));
	m_contentTabs->addTab(tr("Chat"));
	m_contentTabs->addTab(tr("Video"));
	new WidgetMotion::TabIndicator(m_contentTabs);
	m_contentTabs->setTabVisible(1, false);
	m_contentTabs->hide();
	auto *placeholderText = new QLabel(tr("No active streams"), content);
	placeholderText->setAlignment(Qt::AlignCenter);
	m_videoHint = placeholderText;
	m_videoHint->setObjectName(QStringLiteral("videoSourcePicker"));
	m_videoHint->setStyleSheet(QStringLiteral("QLabel#videoSourcePicker { background: palette(base); border-bottom-left-radius: 10px; border-bottom-right-radius: 10px; }"));
	m_videoHint->hide();
	m_divider = new CompactDivider(*this, *qdwLog, *m_contentTabs, [this]() { updateCompactLayout(); });
	layout->addWidget(m_contentTabs);
	layout->addWidget(m_videoHint, 1);
	layout->addWidget(m_videoSplitter.get(), 1);
	qdwLog->setWidget(content);
	connect(m_contentTabs, &QTabBar::tabBarClicked, this, [this](int index) {
		if (index >= 0 && index == m_contentTabs->currentIndex()) {
			m_divider->expand();
		}
	});
	connect(m_contentTabs, &QTabBar::currentChanged, this, [this]() {
		if (m_divider->folded()) {
			m_divider->expand();
		} else {
			updateCompactLayout();
		}
	});
	connect(m_videoPreview.get(), &VideoPreview::previewVisible, this, [this](bool visible) {
		if (!m_serverVideo)
			return;
		const bool placeholder = m_compact && !m_divider->folded() && m_contentTabs->currentIndex() == 1 && !visible;
		m_videoHint->setVisible(m_serverVideo && placeholder);
		m_videoSplitter->setVisible(!placeholder && !(m_compact && m_divider->folded()));
		if (m_compact && m_contentTabs->currentIndex() == 1)
			m_divider->applyHeight(true, visible ? m_videoPreview->minimumHeight() : 110);
	});
	auto *videoMenu = menubar->addMenu(tr("&Video"));
	m_videoMenu = videoMenu;
	menubar->insertMenu(qmConfig->menuAction(), videoMenu);
	videoMenu->menuAction()->setVisible(false);
#ifdef USE_VIDEO_CODEC
	auto *stopSharing = videoMenu->addAction(tr("Stop sharing"), m_videoPreview.get(), &VideoPreview::stopSharing);
	stopSharing->setVisible(false);
	connect(m_videoPreview.get(), &VideoPreview::sharingChanged, stopSharing, &QAction::setVisible);
	using VideoControl = MumbleProto::VideoControl;
	connect(m_videoPreview.get(), &VideoPreview::publishRequested, this,
			[this](bool camera, QSize size, unsigned int request, unsigned int channel, const QByteArray &preview) {
		if (!m_serverVideo || !Global::get().sh)
			return;
		VideoControl message;
		message.set_operation(VideoControl::PUBLISH);
		message.set_request_id(request);
		message.set_channel_id(channel);
		message.set_source(camera ? VideoControl::CAMERA : VideoControl::DISPLAY);
		message.set_width(static_cast< unsigned int >(size.width()));
		message.set_height(static_cast< unsigned int >(size.height()));
		if (!preview.isEmpty())
			message.set_preview_rgb(preview.toStdString());
		Global::get().sh->sendMessage(message);
	});
	connect(m_videoPreview.get(), &VideoPreview::publishStopped, this, [this](unsigned int stream) {
		if (!m_serverVideo || !Global::get().sh)
			return;
		m_screenAudio->stop(stream);
		Global::get().sh->cancelVideoFrames(stream);
		VideoControl message;
		message.set_operation(VideoControl::STOP);
		message.set_stream_id(stream);
		Global::get().sh->sendMessage(message);
	});
	connect(m_videoPreview.get(), &VideoPreview::encodedFrame, this,
			[this](unsigned int stream, quint64 number, bool keyframe, const QByteArray &bytes) {
		auto *handler = Global::get().sh.get();
		if (!m_serverVideo || !handler)
			return;
		handler->queueVideoFrame(stream, number, keyframe, bytes);
	});
#endif
	auto *panel = videoMenu->addAction(tr("Show video panel"));
	panel->setCheckable(true);
	panel->setChecked(true);
	connect(panel, &QAction::triggered, this, [this](bool open) {
		if (m_compact)
			return;
		if (!open)
			m_videoHeight = m_videoSplitter->sizes().first();
		m_desktopVideoFolded = !open;
		const int total = m_videoSplitter->height();
		const int target = open ? (m_videoHeight > 0 ? qMin(m_videoHeight, total * 9 / 10) : total * 2 / 3) : 0;
		m_videoSplitter->setSizes({ target, total - target });
		m_videoPreview->setGridFolded(!open);
	});
	connect(m_videoSplitter.get(), &QSplitter::splitterMoved, this, [this, panel]() {
		if (m_compact || !m_serverVideo)
			return;
		const int height = m_videoSplitter->sizes().first();
		if (height > 0)
			m_videoHeight = height;
		m_desktopVideoFolded = height == 0;
		panel->setChecked(!m_desktopVideoFolded);
		m_videoPreview->setGridFolded(m_desktopVideoFolded);
	});
	m_streamActions = new QActionGroup(this);
	m_streamActions->setExclusive(false);
	connect(m_streamActions, &QActionGroup::triggered, this, [this, panel](QAction *stream) {
		if (!m_compact && m_desktopVideoFolded && stream->isChecked())
			panel->trigger();
	});
	connect(videoMenu, &QMenu::aboutToShow, this, [this, panel]() {
		panel->setVisible(!m_compact);
	});
	connect(this, &MainWindow::disconnectedFromServer, this, [this, videoMenu]() {
		m_serverVideo = false;
		videoMenu->menuAction()->setVisible(false);
		m_contentTabs->setTabVisible(1, false);
		m_contentTabs->setCurrentIndex(0);
		updateCompactLayout();
		pmModel->clearVideoStream();
		for (auto *action : m_streamActions->actions())
			action->setChecked(false);
		m_videoPreview->setSharingAvailable(false);
		qDeleteAll(m_streamActions->actions());
	});
	connect(m_videoPreview.get(), &VideoPreview::sourceRequested, this, [this, panel]() {
		if (!m_compact && m_desktopVideoFolded)
			panel->trigger();
		if (m_compact) {
			m_contentTabs->setCurrentIndex(1);
			m_divider->expand();
		}
	});
#ifdef USE_VIDEO_CODEC
	auto *shareButton = m_sidebar->addSharingButton();
	auto *shareMenu = new QMenu(shareButton);
	shareButton->setMenu(shareMenu);
	auto *screen = m_videoPreview->screenAction();
	auto *camera = m_videoPreview->cameraAction();
	auto refreshShare = [shareButton, screen, camera]() {
		shareButton->setVisible(screen->isVisible() || camera->isVisible());
		shareButton->setIcon(camera->isChecked() && !screen->isChecked() ? camera->icon() : screen->icon());
		shareButton->setToolTip(screen->toolTip() + QLatin1Char('\n') + camera->toolTip());
		shareButton->setAccessibleName(screen->text() + QStringLiteral(", ") + camera->text());
	};
	for (auto *action : { screen, camera }) {
		videoMenu->addAction(action);
		shareMenu->addAction(action);
		connect(action, &QAction::changed, shareButton, refreshShare);
	}
	refreshShare();
	m_screenAudio = new ScreenAudioSender(shareMenu, videoMenu);
	connect(this, &MainWindow::disconnectedFromServer, m_screenAudio, [this]() { m_screenAudio->stop(); });
#endif
	connect(this, &MainWindow::disconnectedFromServer, m_videoPreview.get(), &VideoPreview::stop);
#endif

	pmModel = new UserModel(qtvUsers);
#ifdef USE_VIDEO
	connect(m_videoPreview.get(), &VideoPreview::participantHovered, this,
			[this](unsigned int session, QWidget *tile, QPoint globalPosition) {
				if (auto *user = ClientUser::get(session))
					ProfileCard::display(tile, pmModel->index(user), user, globalPosition, false);
			});
	connect(m_videoPreview.get(), &VideoPreview::participantMenuRequested, this,
			[this](unsigned int session, QPoint globalPosition) {
				auto *user = ClientUser::get(session);
				if (!user)
					return;
				const auto index = pmModel->index(user);
				if (!index.isValid())
					return;
				qtvUsers->setCurrentIndex(index);
				qpContextPosition = QPoint();
				cuContextUser = user;
				qmUser->exec(globalPosition);
				cuContextUser.clear();
			});
	// Sample the latest meter readings only while a participant is speaking or fading out.
	auto *levels = new QTimer(m_videoPreview.get());
	levels->setInterval(16);
	connect(levels, &QTimer::timeout, this, [this, levels, fading = QSet<unsigned int>()]() mutable {
		QSet<unsigned int> active;
		if (m_videoPreview->isVisible()) {
			for (auto *speaker : ClientUser::getTalking()) {
				if (!m_videoPreview->hasParticipant(speaker->uiSession))
					continue;
				active.insert(speaker->uiSession);
				const float power = speaker->speechLevel.load(std::memory_order_relaxed);
				m_videoPreview->setSpeechLevel(speaker->uiSession, 0.26f + 0.74f * power);
			}
		}
		for (auto session : fading - active) {
			if (!m_videoPreview->setSpeechLevel(session, 0))
				fading.remove(session);
		}
		fading.unite(active);
		if (active.isEmpty() && fading.isEmpty())
			levels->stop();
	});
	connect(m_videoPreview.get(), &VideoPreview::previewVisible, levels, [levels](bool visible) {
		if (visible)
			levels->start();
	});
	auto *roster = new QTimer(this);
	roster->setSingleShot(true);
	auto scheduleRoster = [roster]() {
		if (!roster->isActive())
			roster->start(0);
	};
	auto updateTile = [this, levels](ClientUser *user) {
		if (!user || !m_videoPreview->hasParticipant(user->uiSession))
			return;
		const bool deaf = user->bSelfDeaf || user->bDeaf;
		const bool muted = user->bSelfMute || user->bMute || user->bSuppress;
		QIcon status;
		if (deaf)
			status = user->bDeaf ? qiIconDeafServer : qiIconDeafSelf;
		else if (muted)
			status = user->bSuppress ? qiIconMuteSuppressed : user->bMute ? qiIconMuteServer : qiIconMuteSelf;
		if (user->tsState != Settings::Passive && !levels->isActive())
			levels->start();
		m_videoPreview->updateParticipant(user->uiSession, user->qsName, pmModel->avatarFor(user, false), status,
										 deaf ? tr("Deafened") : muted ? tr("Muted") : QString());
	};
	connect(roster, &QTimer::timeout, this, [this, updateTile]() {
		auto *self = ClientUser::get(Global::get().uiSession);
		if (!m_serverVideo || !self || !self->cChannel)
			return;
		QSet< unsigned int > sessions;
		for (auto *member : self->cChannel->qlUsers) {
			auto *user = ClientUser::get(member->uiSession);
			if (user && !user->cameraStream)
				sessions.insert(user->uiSession);
		}
		m_videoPreview->setParticipants(sessions);
		for (unsigned int session : sessions)
			updateTile(ClientUser::get(session));
		m_videoPreview->showStreamOffers();
	});
	connect(this, &MainWindow::serverSynchronized, this, scheduleRoster);
	connect(this, &MainWindow::disconnectedFromServer, this, [this, roster]() {
		roster->stop();
		m_videoPreview->setParticipants({});
	});
	connect(pmModel, &UserModel::userAdded, this, scheduleRoster);
	connect(pmModel, &UserModel::userRemoved, this, scheduleRoster);
	connect(pmModel, &UserModel::userMoved, this, scheduleRoster);
	connect(pmModel, &UserModel::userMoved, this, [this](unsigned int session) {
		auto *user = ClientUser::get(session);
		if (!user || !qtvUsers->isAnimated() || !qtvUsers->isVisible() || !Global::get().uiSession)
			return;
		if (auto *previous = user->findChild< QVariantAnimation * >(QStringLiteral("channelMove")))
			delete previous;
		auto *motion = new QVariantAnimation(user);
		motion->setObjectName(QStringLiteral("channelMove"));
		motion->setDuration(185);
		motion->setEasingCurve(QEasingCurve::OutCubic);
		motion->setStartValue(0.);
		motion->setEndValue(1.);
		connect(motion, &QVariantAnimation::valueChanged, qtvUsers, [this, user](const QVariant &progress) {
			user->setProperty("moveProgress", progress.toReal() >= 1. ? QVariant() : progress);
			qtvUsers->update(pmModel->index(user));
		});
		motion->start(QAbstractAnimation::DeleteWhenStopped);
	});
	connect(pmModel, &UserModel::avatarChanged, this, updateTile);
	connect(pmModel, &UserModel::dataChanged, this, [this, scheduleRoster, updateTile](const QModelIndex &row) {
		auto *user = pmModel->getUser(row);
		auto *self = ClientUser::get(Global::get().uiSession);
		if (!user || !self || user->cChannel != self->cChannel)
			return;
		const bool needsTile = !user->cameraStream;
		if (needsTile != m_videoPreview->hasParticipant(user->uiSession))
			scheduleRoster();
		else
			updateTile(user);
	});
#endif
	connect(pmModel, &UserModel::dataChanged, this, [this]() { updateSidebar(); });
	connect(pmModel, &UserModel::avatarChanged, this, [this](ClientUser *user) {
		qtvUsers->update(pmModel->index(user));
		if (user->uiSession == Global::get().uiSession) {
			updateSidebarAvatar();
		}
	});
	connect(m_sidebar.get(), &ChannelSidebar::editProfileRequested, this, [this]() { showProfileMenu(m_sidebar.get()); });
	connect(this, &MainWindow::serverSynchronized, this, [this]() {
		updateSidebar();
		updateSidebarAvatar();
	});
	connect(this, &MainWindow::disconnectedFromServer, this, [this]() { m_sidebar->setAvatar({}); });
	connect(this, &MainWindow::disconnectedFromServer, this, [this]() { updateSidebar(); });
	qtvUsers->setModel(pmModel);
	qtvUsers->setRowHidden(0, QModelIndex(), true);
	qtvUsers->ensurePolished();

	QObject::connect(this, &MainWindow::userAddedChannelListener, pmModel, &UserModel::addChannelListener);
	QObject::connect(
		this, &MainWindow::userRemovedChannelListener, pmModel,
		static_cast< void (UserModel::*)(const ClientUser *, const Channel *) >(&UserModel::removeChannelListener));
	QObject::connect(Global::get().channelListenerManager.get(), &ChannelListenerManager::localVolumeAdjustmentsChanged,
					 pmModel, &UserModel::on_channelListenerLocalVolumeAdjustmentChanged);
	QObject::connect(pmModel, &UserModel::userMoved, this, &MainWindow::on_user_moved);

	// connect slots to PluginManager
	QObject::connect(pmModel, &UserModel::userAdded, Global::get().pluginManager, &PluginManager::on_userAdded);
	QObject::connect(pmModel, &UserModel::userRemoved, Global::get().pluginManager, &PluginManager::on_userRemoved);
	QObject::connect(pmModel, &UserModel::channelAdded, Global::get().pluginManager, &PluginManager::on_channelAdded);
	QObject::connect(pmModel, &UserModel::channelRemoved, Global::get().pluginManager,
					 &PluginManager::on_channelRemoved);
	QObject::connect(pmModel, &UserModel::channelRenamed, Global::get().pluginManager,
					 &PluginManager::on_channelRenamed);

	qaAudioMute->setChecked(Global::get().s.bMute);
	qaAudioDeaf->setChecked(Global::get().s.bDeaf);

	updateAudioToolTips();

#ifdef USE_NO_TTS
	qaAudioTTS->setChecked(false);
	qaAudioTTS->setDisabled(true);
#else
	qaAudioTTS->setChecked(Global::get().s.bTTS);
#endif
	qaFilterToggle->setChecked(Global::get().s.bFilterActive);
	on_qaFilterToggle_triggered();

	qaHelpWhatsThis->setVisible(false);
 qtvUsers->setUniformRowHeights(false);

	qaConfigMinimal->setChecked(Global::get().s.bMinimalView);
	qaConfigMinimal->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")));
	qaConfigHideFrame->setChecked(Global::get().s.bHideFrame);

	connect(gsResetAudio, SIGNAL(down(QVariant)), qaAudioReset, SLOT(trigger()));
	connect(gsUnlink, SIGNAL(down(QVariant)), qaAudioUnlink, SLOT(trigger()));
	connect(gsMinimal, SIGNAL(down(QVariant)), qaConfigMinimal, SLOT(trigger()));

	dtbLogDockTitle = new DockTitleBar();
	qdwLog->setTitleBarWidget(dtbLogDockTitle);

	for (QWidget *w : qdwLog->findChildren< QWidget * >()) {
		w->installEventFilter(dtbLogDockTitle);
		w->setMouseTracking(true);
	}

	dtbChatDockTitle = new DockTitleBar();
	qdwChat->setTitleBarWidget(dtbChatDockTitle);
	qdwChat->installEventFilter(dtbChatDockTitle);
	qteChat->setDefaultText(tr("<center>Not connected</center>"), true);
	qteChat->setEnabled(false);

	QWidget *dummyTitlebar = new QWidget(qdwMinimalViewNote);
	qdwMinimalViewNote->setTitleBarWidget(dummyTitlebar);

	setShowDockTitleBars((Global::get().s.wlWindowLayout == Settings::LayoutCustom) && !Global::get().s.bLockLayout);

#ifdef Q_OS_MACOS
	// Workaround for QTBUG-3116 -- using a unified toolbar on Mac OS X
	// and using restoreGeometry before the window has updated its frameStrut
	// causes the MainWindow to jump around on screen on launch.  Workaround
	// is to call show() to update the frameStrut and set the windowOpacity to
	// 0 to hide any graphical glitches that occur when we add stuff to the
	// window.
	setWindowOpacity(0.0f);
	show();
#endif

	connect(qtvUsers->selectionModel(), SIGNAL(currentChanged(const QModelIndex &, const QModelIndex &)),
			SLOT(qtvUserCurrentChanged(const QModelIndex &, const QModelIndex &)));

	// QtCreator and uic.exe do not allow adding arbitrary widgets
	// such as a MUComboBox to a QToolbar, even though they are supported.
	qcbTransmitMode = new MUComboBox(qtIconToolbar);
	qcbTransmitMode->setObjectName(QLatin1String("qcbTransmitMode"));
	qcbTransmitMode->addItem(tr("Continuous"));
	qcbTransmitMode->addItem(tr("Voice Activity"));
	qcbTransmitMode->addItem(tr("Push-to-Talk"));

	qaTransmitModeSeparator = qtIconToolbar->insertSeparator(qaConfigDialog);
	qaTransmitMode          = qtIconToolbar->insertWidget(qaTransmitModeSeparator, qcbTransmitMode);

	connect(qcbTransmitMode, SIGNAL(activated(int)), this, SLOT(qcbTransmitMode_activated(int)));

	updateTransmitModeComboBox(Global::get().s.atTransmit);

#ifdef Q_OS_WIN
	setupView(false);
#endif

	loadState(Global::get().s.bMinimalView);

	setupView(false);

#ifdef Q_OS_MACOS
	setWindowOpacity(1.0f);
#endif
}

void MainWindow::updateWindowTitle() {
	QString title = QGuiApplication::applicationDisplayName();
	if (Global::get().s.bMinimalView)
		title = tr("Mumble - Minimal View").replace(QLatin1String("Mumble"), title);

	if (!Global::get().windowTitlePostfix.isEmpty()) {
		title += QString::fromLatin1(" | %1").arg(Global::get().windowTitlePostfix);
	}

	setWindowTitle(title);
}

void MainWindow::updateToolbar() {
	bool layoutIsCustom = Global::get().s.wlWindowLayout == Settings::LayoutCustom;
	qtIconToolbar->setMovable(layoutIsCustom && !Global::get().s.bLockLayout);

	// Update the toolbar so the movable flag takes effect.
	if (layoutIsCustom) {
		// Update the toolbar, but keep it in place.
		addToolBar(toolBarArea(qtIconToolbar), qtIconToolbar);
	} else {
		// Update the toolbar, and ensure it is at the top of the window.
		addToolBar(Qt::TopToolBarArea, qtIconToolbar);
	}
}

void MainWindow::updateFavoriteButton() {
	if (Global::get().uiSession == 0) {
		qaServerAddToFavorites->setEnabled(false);
	} else {
		QString host, uname, pw;
		unsigned short port;
		Global::get().sh->getConnectionInfo(host, port, uname, pw);
		qaServerAddToFavorites->setEnabled(!Global::get().db->isFavorite(host, port));
	}
}

// Sets whether or not to show the title bars on the MainWindow's
// dock widgets.
void MainWindow::setShowDockTitleBars(bool doShow) {
	doShow = doShow && !Global::get().s.bSidebarLayout;
	dtbLogDockTitle->setEnabled(doShow);
	dtbChatDockTitle->setEnabled(doShow);
}

MainWindow::~MainWindow() {
	delete m_browser;
	delete qwPTTButtonWidget;
	delete qdwLog->titleBarWidget();
	delete pmModel;
	delete qtvUsers;
	delete Channel::get(ROOT_CHANNEL_ID);
}

void MainWindow::msgBox(QString msg) {
	MessageBoxEvent *mbe = new MessageBoxEvent(msg);
	QApplication::postEvent(this, mbe);
}

#ifdef Q_OS_WIN
bool MainWindow::nativeEvent(const QByteArray &, void *message, qintptr *) {
	MSG *msg = reinterpret_cast< MSG * >(message);
	if (msg->message == WM_DEVICECHANGE && msg->wParam == DBT_DEVNODES_CHANGED)
		uiNewHardware++;

	return false;
}
#endif

void MainWindow::closeEvent(QCloseEvent *e) {
	ServerHandlerPtr sh               = Global::get().sh;
	QuitBehavior quitBehavior         = Global::get().s.quitBehavior;
	const bool alwaysAsk              = quitBehavior == QuitBehavior::ALWAYS_ASK;
	const bool askDueToConnected      = sh && sh->isRunning() && quitBehavior == QuitBehavior::ASK_WHEN_CONNECTED;
	const bool alwaysMinimize         = quitBehavior == QuitBehavior::ALWAYS_MINIMIZE;
	const bool minimizeDueToConnected = sh && sh->isRunning() && quitBehavior == QuitBehavior::MINIMIZE_WHEN_CONNECTED;

	if (!forceQuit && (alwaysAsk || askDueToConnected)) {
		QMessageBox mb(QMessageBox::Warning, QLatin1String("Mumble"),
					   tr("Are you sure you want to close Mumble? Perhaps you prefer to minimize it instead?"),
					   QMessageBox::NoButton, this);
		QCheckBox *qcbRemember   = new QCheckBox(tr("Remember this setting"));
		QPushButton *qpbClose    = mb.addButton(tr("Close"), QMessageBox::YesRole);
		QPushButton *qpbMinimize = mb.addButton(tr("Minimize"), QMessageBox::NoRole);
		QPushButton *qpbCancel   = mb.addButton(tr("Cancel"), QMessageBox::RejectRole);
		mb.setDefaultButton(qpbClose);
		mb.setEscapeButton(qpbCancel);
		mb.setCheckBox(qcbRemember);
		mb.exec();
		if (mb.clickedButton() == qpbMinimize) {
			setWindowState(windowState() | Qt::WindowMinimized);
			e->ignore();

			// If checkbox is checked and not connected, always minimize
			// If checkbox is checked and connected, always minimize when connected
			if (qcbRemember->isChecked() && !(sh && sh->isRunning())) {
				Global::get().s.quitBehavior = QuitBehavior::ALWAYS_MINIMIZE;
			} else if (qcbRemember->isChecked()) {
				Global::get().s.quitBehavior = QuitBehavior::MINIMIZE_WHEN_CONNECTED;
			}

			return;
		} else if (mb.clickedButton() == qpbCancel) {
			e->ignore();
			return;
		}

		// If checkbox is checked, quit always
		if (qcbRemember->isChecked()) {
			Global::get().s.quitBehavior = QuitBehavior::ALWAYS_QUIT;
		}
	} else if (!forceQuit && (alwaysMinimize || minimizeDueToConnected)) {
		setWindowState(windowState() | Qt::WindowMinimized);
		e->ignore();
		return;
	}

	sh.reset();

	storeState(Global::get().s.bMinimalView);

	if (Global::get().talkingUI && Global::get().talkingUI->isVisible()) {
		// Save the TalkingUI's position if it is visible
		// Note that we explicitly don't save the whole geometry as the TalkingUI's size
		// is a flexible thing that'll adjust automatically anyways.
		Global::get().s.qpTalkingUI_Position = Global::get().talkingUI->pos();
	}

	if (m_searchDialog) {
		// Save position of search dialog
		Global::get().s.searchDialogPosition = { m_searchDialog->x(), m_searchDialog->y() };
	}

	if (qwPTTButtonWidget) {
		qwPTTButtonWidget->close();
		qwPTTButtonWidget->deleteLater();
		qwPTTButtonWidget = nullptr;
	}
	Global::get().bQuit = true;

	QMainWindow::closeEvent(e);

	qApp->exit(restartOnQuit ? MUMBLE_EXIT_CODE_RESTART : 0);
}

void MainWindow::hideEvent(QHideEvent *e) {
#ifdef USE_OVERLAY
	if (Global::get().ocIntercept) {
		QMetaObject::invokeMethod(Global::get().ocIntercept, "hideGui", Qt::QueuedConnection);
		e->ignore();
		return;
	}
#endif
	QMainWindow::hideEvent(e);
}

void MainWindow::showEvent(QShowEvent *e) {
	QMainWindow::showEvent(e);
}

void MainWindow::changeEvent(QEvent *e) {
	// Parse minimize event
	if (e->type() == QEvent::WindowStateChange) {
		// This code block is not triggered on (X)Wayland due to a Qt bug we can do nothing about (QTBUG-74310)
		QWindowStateChangeEvent *windowStateEvent = static_cast< QWindowStateChangeEvent * >(e);
		if (windowStateEvent) {
			bool wasMinimizedState = (windowStateEvent->oldState() & Qt::WindowMinimized);
			bool isMinimizedState  = (windowState() & Qt::WindowMinimized);
			if (!wasMinimizedState && isMinimizedState) {
				emit windowMinimized();
			}
			return;
		}
	}

	// The window has just received focus after being in the background
	if (e->type() == QEvent::ActivationChange) {
		if (isActiveWindow()) {
			emit windowActivated();
		}
		return;
	}

	if (e->type() == QEvent::ThemeChange) {
		Themes::apply();
	}

	QWidget::changeEvent(e);
}

void MainWindow::keyPressEvent(QKeyEvent *e) {
	// Pressing F6 switches between the main
	// window's main widgets, making it easier
	// to navigate Mumble's MainWindow with only
	// a keyboard.
	if (e->key() == Qt::Key_F6) {
		focusNextMainWidget();
	} else {
		QMainWindow::keyPressEvent(e);
	}
}

/// focusNextMainWidget switches the focus to the next main
/// widget of the MainWindow.
///
/// This is used to implement behavior where pressing F6
/// switches between major elements of an application.
/// This behavior is for example seen in Windows's (File) Explorer.
///
/// The main widgets are qteLog (the log view), qteChat (chat input bar)
/// and qtvUsers (users tree view).
void MainWindow::focusNextMainWidget() {
	QWidget *mainFocusWidgets[] = {
		qteLog,
		qteChat,
		qtvUsers,
	};
	const int numMainFocusWidgets = sizeof(mainFocusWidgets) / sizeof(mainFocusWidgets[0]);

	int currentMainFocusWidgetIndex = -1;

	QWidget *w = focusWidget();
	for (int i = 0; i < numMainFocusWidgets; i++) {
		QWidget *mainFocusWidget = mainFocusWidgets[i];
		if (w == mainFocusWidget || w->isAncestorOf(mainFocusWidget)) {
			currentMainFocusWidgetIndex = i;
			break;
		}
	}

	Q_ASSERT(currentMainFocusWidgetIndex != -1);

	int nextMainFocusWidgetIndex = (currentMainFocusWidgetIndex + 1) % numMainFocusWidgets;
	QWidget *nextMainFocusWidget = mainFocusWidgets[nextMainFocusWidgetIndex];
	nextMainFocusWidget->setFocus();
}

void MainWindow::updateAudioToolTips() {
	if (Global::get().s.bMute)
		qaAudioMute->setToolTip(tr("Unmute yourself"));
	else
		qaAudioMute->setToolTip(tr("Mute yourself"));

	if (Global::get().s.bDeaf)
		qaAudioDeaf->setToolTip(tr("Undeafen yourself"));
	else
		qaAudioDeaf->setToolTip(tr("Deafen yourself"));
}

void MainWindow::refreshThemeIcons() {
	if (!m_titleBar || !m_layoutReady) {
		return;
	}
	auto setToggleIcons = [](QAction *action, const char *off, const char *on) {
		QIcon icon{ QLatin1String(off) };
		icon.addFile(QLatin1String(on), QSize(), QIcon::Normal, QIcon::On);
		icon.addFile(QLatin1String(on), QSize(), QIcon::Active, QIcon::On);
		action->setIcon(icon);
	};
	qaServerConnect->setIcon(QIcon(QLatin1String("skin:categories/applications-internet.svg")));
	qaServerDisconnect->setIcon(QIcon(QLatin1String("skin:disconnect.svg")));
	qaServerAddToFavorites->setIcon(QIcon(QLatin1String("skin:emblems/emblem-favorite.svg")));
	qaServerInformation->setIcon(QIcon(QLatin1String("skin:Information_icon.svg")));
	setToggleIcons(qaAudioMute, "skin:actions/audio-input-microphone.svg", "skin:actions/audio-input-microphone-muted.svg");
	setToggleIcons(qaAudioDeaf, "skin:self_undeafened.svg", "skin:deafened_self.svg");
	qaConfigDialog->setIcon(QIcon(QLatin1String("skin:config_basic.png")));
	setToggleIcons(qaFilterToggle, "skin:filter_off.svg", "skin:filter_on.svg");
	qaUserFriendAdd->setIcon(QIcon(QLatin1String("skin:emblems/emblem-favorite.svg")));
	qaUserInformation->setIcon(QIcon(QLatin1String("skin:Information_icon.svg")));
	qaSelfComment->setIcon(QIcon(QLatin1String("skin:self_comment.svg")));
	qaRecording->setIcon(QIcon(QLatin1String("skin:actions/media-record.svg")));
	qaSearch->setIcon(QIcon(QLatin1String("skin:magnifier.svg")));
	qaMoveBack->setIcon(QIcon(QLatin1String("skin:arrow_left.svg")));
	m_titleBar->refreshIcons();
	pmModel->refreshIcons();
#ifdef USE_VIDEO
	if (m_videoPreview)
		m_videoPreview->refreshShareIcons();
#endif
	updateSidebarAvatar();
	m_sidebar->update();
	qtvUsers->viewport()->update();
}

void MainWindow::updateUserModel() {
	UserModel *um = static_cast< UserModel * >(qtvUsers->model());
	um->forceVisualUpdate();
}

void MainWindow::updateTransmitModeComboBox(Settings::AudioTransmit newMode) {
	switch (newMode) {
		case Settings::Continuous:
			qcbTransmitMode->setCurrentIndex(0);
			return;
		case Settings::VAD:
			qcbTransmitMode->setCurrentIndex(1);
			return;
		case Settings::PushToTalk:
			qcbTransmitMode->setCurrentIndex(2);
			return;
	}
}

QMenu *MainWindow::createPopupMenu() {
	if ((Global::get().s.wlWindowLayout == Settings::LayoutCustom) && !Global::get().s.bLockLayout) {
		// We have to explicitly create a menu here instead of simply referring to QMainWindow::createPopupMenu as we
		// don't want a toggle for showing/hiding the minimal view note (which is also present as a QDockWidget). Thus,
		// we have to explicitly add only those widgets that we really want to be toggleable.
		QMenu *menu = new QMenu(this);
		menu->addAction(qdwChat->toggleViewAction());
		menu->addAction(qdwLog->toggleViewAction());
		menu->addAction(qtIconToolbar->toggleViewAction());

		return menu;
	}

	return nullptr;
}

Channel *MainWindow::getContextMenuChannel() {
	if (cContextChannel)
		return cContextChannel.data();

	return nullptr;
}

ClientUser *MainWindow::getContextMenuUser() {
	if (cuContextUser)
		return cuContextUser.data();

	return nullptr;
}

ContextMenuTarget MainWindow::getContextMenuTargets() {
	ContextMenuTarget target;

	if (Global::get().uiSession != 0) {
		QModelIndex idx;

		if (!qpContextPosition.isNull())
			idx = qtvUsers->indexAt(qpContextPosition);

		if (!idx.isValid())
			idx = qtvUsers->currentIndex();

		target.user    = pmModel->getUser(idx);
		target.channel = pmModel->getChannel(idx);

		if (!target.user)
			target.user = getContextMenuUser();

		if (!target.channel)
			target.channel = getContextMenuChannel();
	}

	cuContextUser     = target.user;
	cContextChannel   = target.channel;
	qpContextPosition = QPoint();

	return target;
}

bool MainWindow::handleSpecialContextMenu(const QUrl &url, const QPoint &pos_, bool focus) {
	// This method abuses QUrls for internal data serialization
	// The protocol, host and path parts of the URL may contain
	// special values which are only parsable by this method.

	if (url.scheme() == QString::fromLatin1("clientid")) {
		bool ok = false;
		QString maybeUserHash(url.host());
		if (maybeUserHash.length() == 40) {
			ClientUser *cu = pmModel->getUser(maybeUserHash);
			if (cu) {
				cuContextUser = cu;
				ok            = true;
			}
		} else {
			// We expect the host part of the URL to contain the user id in the format
			// id.<id>
			// where <id> is the user id as integer. This is necessary, because QUrl parses
			// plain integers in the host field as IP addresses
			QByteArray qbaServerDigest = QByteArray::fromBase64(url.path().remove(0, 1).toLatin1());
			QString id                 = url.host().split(".").value(1, "-1");
			cuContextUser              = ClientUser::get(id.toUInt(&ok, 10));
			ServerHandlerPtr sh        = Global::get().sh;
			ok                         = ok && sh && (qbaServerDigest == sh->qbaDigest);
		}
		if (ok && cuContextUser) {
			if (focus) {
				ProfileCard::display(qteLog->viewport(), pmModel->index(cuContextUser.data()), cuContextUser.data(),
									 pos_, true);
			} else {
				qpContextPosition = QPoint();
				qmUser->exec(pos_, nullptr);
			}
		}
		cuContextUser.clear();
	} else if (url.scheme() == QString::fromLatin1("channelid")) {
		// We expect the host part of the URL to contain the channel id in the format
		// id.<id>
		// where <id> is the channel id as integer. This is necessary, because QUrl parses
		// plain integers in the host field as IP addresses
		bool ok;
		QByteArray qbaServerDigest = QByteArray::fromBase64(url.path().remove(0, 1).toLatin1());
		QString id                 = url.host().split(".").value(1, "-1");
		cContextChannel            = Channel::get(id.toUInt(&ok, 10));
		ServerHandlerPtr sh        = Global::get().sh;
		ok                         = ok && sh && (qbaServerDigest == sh->qbaDigest);
		if (ok) {
			if (focus) {
				qtvUsers->setCurrentIndex(pmModel->index(cContextChannel.data()));
				qteChat->setFocus();
			} else {
				qpContextPosition = QPoint();
				qmChannel->exec(pos_, nullptr);
			}
		}
		cContextChannel.clear();
	} else {
		return false;
	}
	return true;
}

void MainWindow::on_qtvUsers_customContextMenuRequested(const QPoint &mpos, bool usePositionForGettingContext) {
	QModelIndex idx = qtvUsers->indexAt(mpos);
	if (!idx.isValid() || !usePositionForGettingContext) {
		idx = qtvUsers->currentIndex();
	} else {
		qtvUsers->setCurrentIndex(idx);
	}

	ClientUser *p    = pmModel->getUser(idx);
	Channel *channel = pmModel->getChannel(idx);

	qpContextPosition = mpos;
	if (pmModel->isChannelListener(idx)) {
		// Have a separate context menu for listeners
		QModelIndex parent = idx.parent();

		if (parent.isValid()) {
			// Find the channel in which the action was triggered and set it
			// in order to be able to obtain it in the action itself
			cContextChannel = pmModel->getChannel(parent);
		}
		cuContextUser.clear();
		qmListener->exec(qtvUsers->mapToGlobal(mpos), nullptr);
		cuContextUser.clear();
		cContextChannel.clear();
	} else {
		if (p) {
			cuContextUser.clear();
			if (!usePositionForGettingContext) {
				cuContextUser = p;
			}

			qmUser->exec(qtvUsers->mapToGlobal(mpos), nullptr);
			cuContextUser.clear();
		} else {
			cContextChannel.clear();

			if (!usePositionForGettingContext && channel) {
				cContextChannel = channel;
			}

			qmChannel->exec(qtvUsers->mapToGlobal(mpos), nullptr);
			cContextChannel.clear();
		}
	}
	qpContextPosition = QPoint();
}

void MainWindow::on_qteLog_customContextMenuRequested(const QPoint &mpos) {
	QString link = qteLog->anchorAt(mpos);
	if (!link.isEmpty()) {
		QUrl l(link);

		if (handleSpecialContextMenu(l, qteLog->mapToGlobal(mpos)))
			return;
	}

	QPoint contentPosition =
		QPoint(QApplication::isRightToLeft()
				   ? (qteLog->horizontalScrollBar()->maximum() - qteLog->horizontalScrollBar()->value())
				   : qteLog->horizontalScrollBar()->value(),
			   qteLog->verticalScrollBar()->value());
	QMenu *menu = qteLog->createStandardContextMenu(mpos + contentPosition);

	QTextCursor cursor  = qteLog->cursorForPosition(mpos);
	QTextCharFormat fmt = cursor.charFormat();

	// Work around imprecise cursor image identification
	// Apparently, the cursor is shifted half the characters width to the right on the image
	// element. This is in contrast to hyperlinks for example, which have correct edge detection.
	// For the image, we get the right half (plus the left half of the next character) for the
	// image, and have to move the cursor forward to also detect on the left half of the image
	// (plus the right half of the previous character).
	// It is unclear why we have to use NextCharacter instead of PreviousCharacter.
	if (fmt.objectType() == QTextFormat::NoObject) {
		cursor.movePosition(QTextCursor::NextCharacter);
		fmt = cursor.charFormat();
	}
	if (cursor.charFormat().isImageFormat()) {
		menu->addSeparator();
		menu->addAction(tr("Save Image As..."), this, SLOT(saveImageAs(void)));

		QAction *testItem = menu->addAction(tr("Open Image"));
		connect(testItem, &QAction::triggered, this, &MainWindow::showImageDialog);

		qtcSaveImageCursor = cursor;
	}

	menu->addSeparator();
	menu->addAction(tr("Clear"), qteLog, SLOT(clear(void)));
	menu->exec(qteLog->mapToGlobal(mpos));
	delete menu;
}

void MainWindow::saveImageAs() {
	QDateTime now = QDateTime::currentDateTime();
	QString defaultFname =
		QString::fromLatin1("Mumble-%1.jpg").arg(now.toString(QString::fromLatin1("yyyy-MM-dd-HHmmss")));

	QString fname = QFileDialog::getSaveFileName(this, tr("Save Image File"), getImagePath(defaultFname),
												 tr("Images (*.png *.jpg *.jpeg)"));
	if (fname.isNull()) {
		return;
	}

	QString resName = qtcSaveImageCursor.charFormat().toImageFormat().name();
	QVariant res    = qteLog->document()->resource(QTextDocument::ImageResource, resName);
	QImage img      = res.value< QImage >();
	bool ok         = img.save(fname);
	if (!ok) {
		// In case fname did not contain a file extension, try saving with an
		// explicit format.
		ok = img.save(fname, "PNG");
	}

	updateImagePath(fname);

	if (!ok) {
		Global::get().l->log(Log::Warning, tr("Could not save image: %1").arg(fname.toHtmlEscaped()));
	}
}

QString MainWindow::getImagePath(QString filename) const {
	if (Global::get().s.qsImagePath.isEmpty() || !QDir(Global::get().s.qsImagePath).exists()) {
		Global::get().s.qsImagePath = QStandardPaths::writableLocation(QStandardPaths::PicturesLocation);
	}
	if (filename.isEmpty()) {
		return Global::get().s.qsImagePath;
	}
	return Global::get().s.qsImagePath + QDir::separator() + filename;
}

void MainWindow::updateImagePath(QString filepath) const {
	QFileInfo fi(filepath);
	Global::get().s.qsImagePath = fi.absolutePath();
}

void MainWindow::setTransmissionMode(Settings::AudioTransmit mode) {
	if (Global::get().s.atTransmit != mode) {
		Global::get().s.atTransmit = mode;

		switch (mode) {
			case Settings::Continuous:
				Global::get().l->log(Log::Information, tr("Transmit Mode set to Continuous"));
				break;
			case Settings::VAD:
				Global::get().l->log(Log::Information, tr("Transmit Mode set to Voice Activity"));
				break;
			case Settings::PushToTalk:
				Global::get().l->log(Log::Information, tr("Transmit Mode set to Push-to-Talk"));
				break;
		}

		emit transmissionModeChanged(mode);
	}
}

void MainWindow::on_qaSearch_triggered() {
	toggleSearchDialogVisibility();
}

void MainWindow::toggleSearchDialogVisibility() {
	if (!m_searchDialog) {
		m_searchDialog = new Search::SearchDialog(this);

		QPoint position = Global::get().s.searchDialogPosition;

		if (position == Settings::UNSPECIFIED_POSITION) {
			// Get MainWindow's position on screen
			position = mapToGlobal(QPoint(0, 0));
		}

		if (QtUtils::positionIsOnScreen(position)) {
			// Move the search dialog to the same origin as the MainWindow is
			m_searchDialog->move(position);
		}
	}

	m_searchDialog->setVisible(!m_searchDialog->isVisible());
}

void MainWindow::enableRecording(bool recordingAllowed) {
	qaRecording->setEnabled(recordingAllowed);

	Global::get().recordingAllowed = recordingAllowed;

	if (!recordingAllowed && voiceRecorderDialog) {
		voiceRecorderDialog->reject();
	}
}

void MainWindow::on_user_moved(unsigned int sessionID, const std::optional< unsigned int > &prevChannelID,
							   unsigned int newChannelID) {
	if (sessionID == Global::get().uiSession && prevChannelID.has_value()) {
		if (prevChannelID != m_movedBackFromChannel) {
			// Add to stack of previous channels
			m_previousChannels.push(prevChannelID.value());
			qaMoveBack->setEnabled(true);
		} else {
			m_movedBackFromChannel.reset();
		}
	}

	(void) newChannelID;
}

void MainWindow::on_qaMoveBack_triggered() {
	if (m_previousChannels.empty()) {
		return;
	}

	Channel *prevChannel = Channel::get(m_previousChannels.top());
	m_previousChannels.pop();

	if (!prevChannel) {
		Global::get().l->log(Log::Warning,
							 tr("The channel you have been in previously no longer exists on this server."));
		qaMoveBack->setEnabled(false);
		return;
	}

	ClientUser *self = ClientUser::get(Global::get().uiSession);
	if (!self) {
		qaMoveBack->setEnabled(false);
		return;
	}

	ServerHandlerPtr handler = Global::get().sh;
	if (!handler) {
		qaMoveBack->setEnabled(false);
		return;
	}

	// Setting this prevents the user's current channel to be added to the stack
	// of last visited channels. If it was added, the user could only ever cycle
	// between the last channel and the current one.
	m_movedBackFromChannel = self->cChannel->iId;
	handler->joinChannel(Global::get().uiSession, prevChannel->iId);

	qaMoveBack->setEnabled(!m_previousChannels.empty());
}

static void recreateServerHandler() {
	ServerHandlerPtr sh = Global::get().sh;
	if (sh && sh->isRunning()) {
		Global::get().mw->on_qaServerDisconnect_triggered();
		sh->disconnect();
		sh->wait();
		QCoreApplication::instance()->processEvents();
	}

	Global::get().sh.reset();
	while (sh && sh.use_count() > 1) {
		QThread::yieldCurrentThread();
	}
	sh.reset();

	sh = ServerHandlerPtr(new ServerHandler());
	sh->moveToThread(sh.get());
	Global::get().sh = sh;
	QObject::connect(sh.get(), &QThread::finished, Global::get().mw, []() {
		if (Global::get().mw) {
			Global::get().mw->showServerBrowser();
		}
	}, Qt::QueuedConnection);
	Global::get().mw->connect(sh.get(), SIGNAL(connected()), Global::get().mw, SLOT(serverConnected()));
	Global::get().mw->connect(sh.get(), SIGNAL(disconnected(QAbstractSocket::SocketError, QString)), Global::get().mw,
							  SLOT(serverDisconnected(QAbstractSocket::SocketError, QString)));
	Global::get().mw->connect(sh.get(), SIGNAL(error(QAbstractSocket::SocketError, QString)), Global::get().mw,
							  SLOT(resolverError(QAbstractSocket::SocketError, QString)));

	QObject::connect(sh.get(), &ServerHandler::disconnected, Global::get().talkingUI,
					 &TalkingUI::on_serverDisconnected);

	// We have to use direct connections for these here as the PluginManager must be able to access the connection's ID
	// and in order for that to be possible the (dis)connection process must not proceed in the background.
	Global::get().pluginManager->connect(sh.get(), &ServerHandler::connected, Global::get().pluginManager,
										 &PluginManager::on_serverConnected, Qt::DirectConnection);
	// We connect the plugin manager to "aboutToDisconnect" instead of "disconnect" in order for the slot to be
	// guaranteed to be completed *before* the actual disconnect logic (e.g. MainWindow::serverDisconnected) kicks in.
	// In order for that to work it is ESSENTIAL to use a DIRECT CONNECTION!
	Global::get().pluginManager->connect(sh.get(), &ServerHandler::aboutToDisconnect, Global::get().pluginManager,
										 &PluginManager::on_serverDisconnected, Qt::DirectConnection);
}

void MainWindow::openUrl(const QUrl &url) {
	Global::get().l->log(Log::Information,
						 tr("Opening URL %1").arg(url.toString(QUrl::RemovePassword).toHtmlEscaped()));
	if (url.scheme() == QLatin1String("file")) {
		QFile f(url.toLocalFile());
		if (!f.exists() || !f.open(QIODevice::ReadOnly)) {
			Global::get().l->log(Log::Warning, tr("File does not exist"));
			return;
		}
		f.close();

		try {
			Settings newSettings;
			newSettings.load(f.fileName());

			std::swap(newSettings, Global::get().s);

			Global::get().l->log(Log::Warning, tr("Settings merged from file."));
		} catch (const std::exception &) {
			Global::get().l->log(Log::Warning, tr("Invalid settings file encountered."));
		}

		return;
	}

	if (url.scheme() != QLatin1String("mumble")) {
		Global::get().l->log(Log::Warning, tr("URL scheme is not 'mumble'"));
		return;
	}

	Version::full_t thisVersion   = Version::get();
	Version::full_t targetVersion = Version::UNKNOWN;

	QUrlQuery query(url);
	QString version = query.queryItemValue(QLatin1String("version"));
	if (version.size() > 0) {
		targetVersion = Version::fromString(version);
		if (targetVersion == Version::UNKNOWN) {
			// The version format is invalid
			Global::get().l->log(Log::Warning,
								 QObject::tr("The provided URL uses an invalid version format: \"%1\"").arg(version));
			return;
		}
	}

	// With no version parameter given assume the link refers to our version
	if (targetVersion == Version::UNKNOWN) {
		targetVersion = thisVersion;
	}

	// We can't handle URLs for versions < 1.2.0
	const bool isPre_120 = targetVersion < Version::fromComponents(1, 2, 0);
	// We also can't handle URLs for versions newer than the running Mumble instance
	const bool isFuture = thisVersion < targetVersion;

	if (isPre_120 || isFuture) {
		Global::get().l->log(
			Log::Warning,
			tr("This version of Mumble can't handle URLs for Mumble version %1").arg(Version::toString(targetVersion)));
		return;
	}

	QString host        = url.host();
	unsigned short port = static_cast< unsigned short >(url.port(DEFAULT_PORT));
	QString user        = url.userName().trimmed();
	if (user.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0) {
		if (host.isEmpty() || !port)
			return;
		const auto password = QInputDialog::getText(this, tr("Sign in as SuperUser"),
			tr("Password for %1").arg(host.toHtmlEscaped()), QLineEdit::Password);
		if (!password.isEmpty()) {
			startConnection(host, port, QStringLiteral("SuperUser"), password);
			qsDesiredChannel = url.path();
		}
		return;
	}
	QString pw;
	qsDesiredChannel    = url.path();
	QString name;

	if (query.hasQueryItem(QLatin1String("title")))
		name = query.queryItemValue(QLatin1String("title"));

	if (Global::get().sh && Global::get().sh->isRunning()) {
		QString oHost, oUser, oPw;
		unsigned short oport;
		Global::get().sh->getConnectionInfo(oHost, oport, oUser, oPw);
		ClientUser *p = ClientUser::get(Global::get().uiSession);

		if ((user.isEmpty() || (p && p->iId >= 0) || (user == oUser))
			&& (host.isEmpty() || ((host == oHost) && (port == oport)))) {
			findDesiredChannel();
			return;
		}
	}

	auto profiles = LocalProfiles::get();
	if (!profiles.valid) {
		QMessageBox::warning(this, tr("Profiles"), tr("Could not read your profiles."));
		return;
	}
	if (profiles.current().name.isEmpty()) {
		editProfile();
		profiles = LocalProfiles::get();
		if (profiles.current().name.isEmpty()) return;
	}
	user = profiles.current().name;
	if (!Global::get().s.bSuppressIdentity) pw = Global::get().db->serverPassword(host,port);

	if (name.isEmpty())
		name = QString::fromLatin1("%1@%2").arg(user).arg(host);

	recreateServerHandler();
	closeServerBrowser();

	Global::get().s.qsLastServer = name;
	rtLast                       = MumbleProto::Reject_RejectType_None;
	bRetryServer                 = true;
	qaServerDisconnect->setEnabled(true);
	Global::get().l->log(Log::Information,
						 tr("Connecting to server %1.").arg(Log::msgColor(host.toHtmlEscaped(), Log::Server)));
	Global::get().sh->setConnectionInfo(host, port, user, pw);
	Global::get().sh->start(QThread::TimeCriticalPriority);
}

/**
 * This function tries to join a desired channel on connect. It gets called
 * directly after server synchronization is completed.
 * @see void MainWindow::msgServerSync(const MumbleProto::ServerSync &msg)
 */
void MainWindow::findDesiredChannel() {
	bool found          = false;
	QStringList qlChans = qsDesiredChannel.split(QLatin1String("/"));
	Channel *chan       = Channel::get(ROOT_CHANNEL_ID);
	QString str         = QString();
	while (chan && qlChans.count() > 0) {
		QString elem = qlChans.takeFirst().toLower();
		if (elem.isEmpty())
			continue;
		if (str.isNull())
			str = elem;
		else
			str = str + QLatin1String("/") + elem;
		for (Channel *c : chan->qlChannels) {
			if (c->qsName.toLower() == str) {
				str   = QString();
				found = true;
				chan  = c;
				break;
			}
		}
	}
	if (found) {
		if (chan != ClientUser::get(Global::get().uiSession)->cChannel) {
			Global::get().sh->joinChannel(Global::get().uiSession, chan->iId);
		}
		qtvUsers->setCurrentIndex(pmModel->index(chan));
	} else if (Global::get().uiSession) {
		qtvUsers->setCurrentIndex(pmModel->index(ClientUser::get(Global::get().uiSession)->cChannel));
	}
	updateMenuPermissions();
}

void MainWindow::setOnTop(bool top) {
	Qt::WindowFlags wf = windowFlags();
	if (wf.testFlag(Qt::WindowStaysOnTopHint) != top) {
		if (top)
			wf |= Qt::WindowStaysOnTopHint;
		else
			wf &= ~Qt::WindowStaysOnTopHint;
		setWindowFlags(wf);
		show();
	}
}

void MainWindow::loadState(const bool minimalView) {
	// The Qt restoreGeometry and restoreState methods are very fragile and can crash the
	// application. Even providing stateVersion() does not prevent all situations where a
	// stored geometry or state will result in a crash loop.
	// Hence, before trying to restore the state or geometry, we overwrite the current saved
	// ones on disk. This prevents a crash loop as the second execution will have the variables
	// unset. In case restoreGeometry and restoreState does not crash the application, we can
	// save the geometry and state again to disk.
	// See: https://github.com/mumble-voip/mumble/issues/7193

	if (Global::get().s.preventWindowStates || Global::get().preventWindowStatesCLI) {
		qWarning() << "Restoring window state and geometry is blocked by settings latch";
		return;
	}

	QByteArray geometry;
	QByteArray state;

	if (minimalView) {
		geometry                               = Global::get().s.qbaMinimalViewGeometry;
		state                                  = Global::get().s.qbaMinimalViewState;
		Global::get().s.qbaMinimalViewGeometry = QByteArray();
		Global::get().s.qbaMinimalViewState    = QByteArray();
	} else {
		geometry                              = Global::get().s.qbaMainWindowGeometry;
		state                                 = Global::get().s.qbaMainWindowState;
		Global::get().s.qbaMainWindowGeometry = QByteArray();
		Global::get().s.qbaMainWindowState    = QByteArray();
	}

	// This will remain true permanently, if we crash during restore
	Global::get().s.preventWindowStates = true;
	Global::get().s.save();

	qInfo() << "Trying to restore window state and geometry";

	if (!geometry.isEmpty()) {
		restoreGeometry(geometry);
	}

	// Fixed sidebar docks are rebuilt in setupView. A saved dock graph can
	// refer to an older toolbar or to a hidden compact page.
	if (!state.isEmpty() && !Global::get().s.bSidebarLayout) {
		restoreState(state, stateVersion());
	}

	qInfo() << "Successfully restored window state and geometry";

	// Write everything back as we did not crash during the restore
	Global::get().s.preventWindowStates = false;
	storeState(minimalView);
	Global::get().s.save();
}

void MainWindow::storeState(const bool minimalView) {
	if (Global::get().s.preventWindowStates || Global::get().preventWindowStatesCLI) {
		return;
	}

	if (minimalView) {
		Global::get().s.qbaMinimalViewGeometry = saveGeometry();
		Global::get().s.qbaMinimalViewState    = saveState(stateVersion());
	} else {
		Global::get().s.qbaMainWindowGeometry = saveGeometry();
		Global::get().s.qbaMainWindowState    = saveState(stateVersion());
	}
}

void MainWindow::setupView(bool toggle_minimize) {
	m_layoutReady = false;
	if (m_browser && (!Global::get().s.bSidebarLayout || Global::get().s.bMinimalView)) {
		closeServerBrowser();
	}
	bool showit = !Global::get().s.bMinimalView;

	if (!Global::get().s.bSidebarLayout) {
		switch (Global::get().s.wlWindowLayout) {
			case Settings::LayoutClassic:
				removeDockWidget(qdwLog);
				addDockWidget(Qt::LeftDockWidgetArea, qdwLog);
				qdwLog->show();
				splitDockWidget(qdwLog, qdwChat, Qt::Vertical);
				qdwChat->show();
				break;
			case Settings::LayoutStacked:
				removeDockWidget(qdwLog);
				addDockWidget(Qt::BottomDockWidgetArea, qdwLog);
				qdwLog->show();
				splitDockWidget(qdwLog, qdwChat, Qt::Vertical);
				qdwChat->show();
				break;
			case Settings::LayoutHybrid:
				removeDockWidget(qdwLog);
				removeDockWidget(qdwChat);
				addDockWidget(Qt::LeftDockWidgetArea, qdwLog);
				qdwLog->show();
				addDockWidget(Qt::BottomDockWidgetArea, qdwChat);
				qdwChat->show();
				break;
			default:
				break;
		}
	}
	updateToolbar();

	qteChat->updateGeometry();

	QRect geom = frameGeometry();

	if (toggle_minimize) {
		storeState(showit);
	}

	Qt::WindowFlags f = Qt::Window;
	const bool customTitleBar =
		Global::get().s.bCustomTitleBar && showit && !qEnvironmentVariableIsSet("MUMBLE_NATIVE_TITLEBAR");
	m_titleBar->setCustomDecoration(customTitleBar);
	if (customTitleBar) {
		f |= Qt::FramelessWindowHint;
	}
	if (!showit) {
		if (Global::get().s.bHideFrame) {
			f |= Qt::FramelessWindowHint;
		}
	}

	if (Global::get().s.aotbAlwaysOnTop == Settings::OnTopAlways
		|| (Global::get().s.bMinimalView && Global::get().s.aotbAlwaysOnTop == Settings::OnTopInMinimal)
		|| (!Global::get().s.bMinimalView && Global::get().s.aotbAlwaysOnTop == Settings::OnTopInNormal)) {
		f |= Qt::WindowStaysOnTopHint;
	}

	if (!graphicsProxyWidget()) {
		m_titleBar->applyWindowFlags(f);
	}

	if (Global::get().s.bShowContextMenuInMenuBar) {
		bool found = false;
		for (QAction *a : menubar->actions()) {
			if (a == qmUser->menuAction()) {
				found = true;
				break;
			}
		}

		if (!found) {
			menubar->insertMenu(qmConfig->menuAction(), qmUser);
			menubar->insertMenu(qmConfig->menuAction(), qmChannel);
		}
	} else {
		menubar->removeAction(qmUser->menuAction());
		menubar->removeAction(qmChannel->menuAction());
	}

	if (Global::get().s.bEnableDeveloperMenu) {
		bool found = false;
		for (QAction *a : menubar->actions()) {
			if (a == qmDeveloper->menuAction()) {
				found = true;
				break;
			}
		}

		if (!found) {
			menubar->insertMenu(qmHelp->menuAction(), qmDeveloper);
		}
	} else {
		menubar->removeAction(qmDeveloper->menuAction());
	}

	if (toggle_minimize) {
		loadState(!showit);
	} else {
		QRect newgeom = frameGeometry();
		resize(geometry().width() - newgeom.width() + geom.width(),
			   geometry().height() - newgeom.height() + geom.height());
		move(geom.x(), geom.y());
	}


	m_sidebar->setSidebarLayout(Global::get().s.bSidebarLayout, !showit);
	const bool framed = showit && Global::get().s.bSidebarLayout;
	qtvUsers->setProfileClearance(showit && !m_compact ? ChannelSidebar::ProfileClearance : 0);
	qtvUsers->setStyleSheet(framed ? PanelStyle::tree() : QString());
	bool attached = false;
#ifdef USE_VIDEO
	attached = m_compact && m_serverVideo;
#endif
	qteLog->setStyleSheet(framed ? PanelStyle::chat(false, attached) : QString());
	qteChat->setStyleSheet(framed ? PanelStyle::chat(true, false) : QString());
	qteChat->setMinimumHeight(framed ? m_sidebar->profileHeight() : 0);
	qteChat->updateGeometry();
	qtIconToolbar->toggleViewAction()->setVisible(!Global::get().s.bSidebarLayout);
	if (Global::get().s.bSidebarLayout) {
		qtIconToolbar->hide();
		if (showit) {
			removeDockWidget(qdwLog);
			removeDockWidget(qdwChat);
			addDockWidget(Qt::RightDockWidgetArea, qdwLog);
			splitDockWidget(qdwLog, qdwChat, Qt::Vertical);
			qdwLog->show();
			qdwChat->show();
			qdwLog->setFeatures(QDockWidget::NoDockWidgetFeatures);
			qdwChat->setFeatures(QDockWidget::NoDockWidgetFeatures);
			resizeDocks({ qdwLog }, { std::max(300, width() - 320) }, Qt::Horizontal);
			resizeDocks({ qdwLog, qdwChat }, { std::max(200, height() - 130), m_sidebar->profileHeight() }, Qt::Vertical);
		}
	} else {
		qdwLog->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
		qdwChat->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetMovable);
	}

	// Explicitly hide UI elements, if we're entering minimal view
	// Note that showing them again is handled above via restoreState/restoreGeometry calls
	if (!showit) {
		qdwLog->setVisible(false);
		qdwChat->setVisible(false);
		qtIconToolbar->setVisible(false);
	}
	menubar->setVisible(showit);
	m_layoutReady = true;
	updateCompactLayout();

	if (showit) {
		qdwMinimalViewNote->hide();
	} else if (!Global::get().sh) {
		// Show the note, if we're not connected to a server
		qdwMinimalViewNote->show();
	}

	// Display the Transmit Mode Dropdown, if configured to do so, otherwise
	// hide it.
	if (Global::get().s.bShowTransmitModeComboBox) {
		qaTransmitMode->setVisible(true);
		qaTransmitModeSeparator->setVisible(true);
	} else {
		qaTransmitMode->setVisible(false);
		qaTransmitModeSeparator->setVisible(false);
	}

	// If activated show the PTT window
	if (Global::get().s.bShowPTTButtonWindow && Global::get().s.atTransmit == Settings::PushToTalk) {
		if (qwPTTButtonWidget) {
			qwPTTButtonWidget->show();
		} else {
			qwPTTButtonWidget = new PTTButtonWidget();
			qwPTTButtonWidget->show();
			connect(qwPTTButtonWidget, SIGNAL(triggered(bool, QVariant)),
					SLOT(on_PushToTalk_triggered(bool, QVariant)));
		}
	} else {
		if (qwPTTButtonWidget) {
			qwPTTButtonWidget->deleteLater();
			qwPTTButtonWidget = nullptr;
		}
	}
}

void MainWindow::on_qaServerConnect_triggered(bool autoconnect) {
	openServerConnectDialog(autoconnect);
}

void MainWindow::on_Reconnect_timeout() {
	if (Global::get().sh->isRunning()) {
		return;
	}

	if (!m_reconnectSoundBlocker) {
		m_reconnectSoundBlocker = std::make_unique< NotificationSoundBlocker >(Log::MsgType::ServerDisconnected);
	}

	Global::get().l->log(Log::Information, tr("Reconnecting."));
	Global::get().sh->start(QThread::TimeCriticalPriority);
}

void MainWindow::on_qmSelf_aboutToShow() {
	ClientUser *user = ClientUser::get(Global::get().uiSession);

	qaServerTexture->setEnabled(user != nullptr);
	qaSelfComment->setEnabled(user != nullptr);

	qaServerTextureRemove->setEnabled(user && !user->qbaTextureHash.isEmpty());

	qaSelfRegister->setEnabled(user && (user->iId < 0) && !user->qsHash.isEmpty()
							   && (Global::get().pPermissions & (ChanACL::SelfRegister | ChanACL::Write)));
	if (Global::get().sh && Global::get().sh->m_version >= Version::fromComponents(1, 2, 3)) {
		qaSelfPrioritySpeaker->setEnabled(user && Global::get().pPermissions & (ChanACL::Write | ChanACL::MuteDeafen));
		qaSelfPrioritySpeaker->setChecked(user && user->bPrioritySpeaker);
	} else {
		qaSelfPrioritySpeaker->setEnabled(false);
		qaSelfPrioritySpeaker->setChecked(false);
	}
}

void MainWindow::on_qaSelfComment_triggered() {
	openSelfCommentDialog();
}

void MainWindow::on_qaSelfRegister_triggered() {
	selfRegister();
}

void MainWindow::qcbTransmitMode_activated(int index) {
	switch (index) {
		case 0: // Continuous
			setTransmissionMode(Settings::Continuous);
			break;
		case 1: // Voice Activity
			setTransmissionMode(Settings::VAD);
			break;
		case 2: // Push-to-Talk
			setTransmissionMode(Settings::PushToTalk);
			break;
	}
}

void MainWindow::on_qmServer_aboutToShow() {
	qmServer->clear();
	qmServer->addAction(qaServerConnect);
	qmServer->addSeparator();
	qmServer->addAction(qaServerDisconnect);
	qmServer->addAction(qaServerInformation);
	qmServer->addAction(qaServerAddToFavorites);
	qmServer->addAction(qaSearch);
	qmServer->addAction(qaServerTokens);
	qmServer->addAction(qaServerUserList);
	qmServer->addAction(qaServerBanList);
#ifndef Q_OS_MACOS
	// On macOS, the "Quit" action is automatically placed in the application menu
	// by Qt when the QAction's menuRole is set to QAction::QuitRole (see MainWindow.ui).
	// Adding it manually to the "Server" menu would result in duplicate entries.
	// See GitHub issue #7151: Move the Quit button to the "Mumble" application menu on macOS.
	qmServer->addSeparator();
	qmServer->addAction(qaQuit);
#endif

	qaServerBanList->setEnabled(Global::get().pPermissions & (ChanACL::Ban | ChanACL::Write));
	qaServerUserList->setEnabled(Global::get().pPermissions & (ChanACL::Register | ChanACL::Write));
	qaServerInformation->setEnabled(Global::get().uiSession != 0);
	updateFavoriteButton();
	qaServerTokens->setEnabled(Global::get().uiSession != 0);

	if (!qlServerActions.isEmpty()) {
		qmServer->addSeparator();
		for (QAction *a : qlServerActions) {
			qmServer->addAction(a);
		}
	}
}

void MainWindow::on_qaServerDisconnect_triggered() {
	disconnectFromServer();
}

void MainWindow::on_qaServerBanList_triggered() {
	openServerBanListDialog();
}

void MainWindow::on_qaServerUserList_triggered() {
	openServerUserListDialog();
}

void MainWindow::on_qaServerInformation_triggered() {
	openServerInformationDialog();
}

void MainWindow::on_qaServerTexture_triggered() {
	changeServerTexture();
}

void MainWindow::on_qaServerTextureRemove_triggered() {
	removeServerTexture();
}

void MainWindow::on_qaServerTokens_triggered() {
	openServerTokensDialog();
}

void MainWindow::voiceRecorderDialog_finished(int) {
	voiceRecorderDialog->deleteLater();
	voiceRecorderDialog = nullptr;
}

void MainWindow::qmUser_aboutToShow() {
	ClientUser *p = getContextMenuTargets().user;

	const ClientUser *self = ClientUser::get(Global::get().uiSession);
	bool isSelf            = p == self;

	qmUser->clear();

	if (self && p && !isSelf && self->cChannel != p->cChannel) {
		qmUser->addAction(qaUserJoin);
		qmUser->addAction(qaUserMove);
		qmUser->addSeparator();
	}

	if (Global::get().pPermissions & (ChanACL::Kick | ChanACL::Ban | ChanACL::Write))
		qmUser->addAction(qaUserKick);
	if (Global::get().pPermissions & (ChanACL::Ban | ChanACL::Write))
		qmUser->addAction(qaUserBan);
	qmUser->addAction(qaUserMute);
	qmUser->addAction(qaUserDeaf);
	if (Global::get().sh && Global::get().sh->m_version >= Version::fromComponents(1, 2, 3))
		qmUser->addAction(qaUserPrioritySpeaker);
	qmUser->addAction(qaUserLocalMute);
	qmUser->addAction(qaUserLocalIgnore);
	if (Global::get().s.bTTS)
		qmUser->addAction(qaUserLocalIgnoreTTS);

	if (p && !isSelf) {
		qmUser->addSeparator();
		qmUser->addAction(m_localVolumeLabel.get());
		m_userLocalVolumeSlider->setUser(p->uiSession);
		qmUser->addAction(m_userLocalVolumeSlider.get());
		qmUser->addSeparator();
	}

	qmUser->addAction(qaUserLocalNickname);

	if (isSelf)
		qmUser->addAction(qaSelfComment);
	else {
		qmUser->addAction(qaUserCommentView);
		qmUser->addAction(qaUserCommentReset);
		qmUser->addAction(qaUserTextureReset);
	}

	qmUser->addAction(qaUserTextMessage);
	if (Global::get().sh && Global::get().sh->m_version >= Version::fromComponents(1, 2, 2))
		qmUser->addAction(qaUserInformation);

	if (p && (p->iId < 0) && !p->qsHash.isEmpty()
		&& (Global::get().pPermissions & ((isSelf ? ChanACL::SelfRegister : ChanACL::Register) | ChanACL::Write))) {
		qmUser->addSeparator();
		qmUser->addAction(qaUserRegister);
	}

	if (p && !p->qsHash.isEmpty() && (!p->qsFriendName.isEmpty() || (p->uiSession != Global::get().uiSession))) {
		qmUser->addSeparator();
		if (p->qsFriendName.isEmpty())
			qmUser->addAction(qaUserFriendAdd);
		else {
			if (p->qsFriendName != p->qsName)
				qmUser->addAction(qaUserFriendUpdate);
			qmUser->addAction(qaUserFriendRemove);
		}
	}

	if (isSelf) {
		qmUser->addSeparator();
		qmUser->addAction(qaAudioMute);
		qmUser->addAction(qaAudioDeaf);
	}

#ifndef Q_OS_MACOS
	if (Global::get().s.bMinimalView) {
		qmUser->addSeparator();
		qmUser->addMenu(qmServer);
		qmUser->addMenu(qmSelf);
		qmUser->addMenu(qmConfig);
		qmUser->addMenu(qmHelp);
	}
#endif

	if (!qlUserActions.isEmpty()) {
		qmUser->addSeparator();
		for (QAction *a : qlUserActions) {
			qmUser->addAction(a);
		}
	}

	if (!p) {
		qaUserKick->setEnabled(false);
		qaUserBan->setEnabled(false);
		qaUserTextMessage->setEnabled(false);
		qaUserLocalNickname->setEnabled(false);
		qaUserLocalMute->setEnabled(false);
		qaUserLocalIgnore->setEnabled(false);
		qaUserLocalIgnoreTTS->setEnabled(false);
		qaUserCommentReset->setEnabled(false);
		qaUserTextureReset->setEnabled(false);
		qaUserCommentView->setEnabled(false);
	} else {
		qaUserKick->setEnabled(!isSelf);
		qaUserBan->setEnabled(!isSelf);
		qaUserTextMessage->setEnabled(true);
		qaUserLocalNickname->setEnabled(!isSelf);
		qaUserLocalMute->setEnabled(!isSelf);
		qaUserLocalIgnore->setEnabled(!isSelf);
		qaUserLocalIgnoreTTS->setEnabled(!isSelf);
		// If the server's version is less than 1.4.0 it won't support the new permission to reset a comment/avatar, so
		// fall back to the old method
		if (Global::get().sh->m_version < Version::fromComponents(1, 4, 0)) {
			qaUserCommentReset->setEnabled(!p->qbaCommentHash.isEmpty()
										   && (Global::get().pPermissions & (ChanACL::Move | ChanACL::Write)));
			qaUserTextureReset->setEnabled(!p->qbaTextureHash.isEmpty()
										   && (Global::get().pPermissions & (ChanACL::Move | ChanACL::Write)));
		} else {
			qaUserCommentReset->setEnabled(
				!p->qbaCommentHash.isEmpty()
				&& (Global::get().pPermissions & (ChanACL::ResetUserContent | ChanACL::Write)));
			qaUserTextureReset->setEnabled(
				!p->qbaTextureHash.isEmpty()
				&& (Global::get().pPermissions & (ChanACL::ResetUserContent | ChanACL::Write)));
		}
		qaUserCommentView->setEnabled(!p->qbaCommentHash.isEmpty());

		qaUserMute->setChecked(p->bMute || p->bSuppress);
		qaUserDeaf->setChecked(p->bDeaf);
		qaUserPrioritySpeaker->setChecked(p->bPrioritySpeaker);
		qaUserLocalMute->setChecked(p->bLocalMute);
		qaUserLocalIgnore->setChecked(p->bLocalIgnore);
		qaUserLocalIgnoreTTS->setChecked(p->bLocalIgnoreTTS);
	}
	updateMenuPermissions();
}

void MainWindow::qmListener_aboutToShow() {
	ClientUser *p = getContextMenuTargets().user;

	bool self = p && (p->uiSession == Global::get().uiSession);

	qmListener->clear();

	if (self) {
		qmListener->addAction(m_localVolumeLabel.get());
		Channel *channel = getContextMenuChannel();
		if (channel) {
			m_listenerVolumeSlider->setListenedChannel(*channel);
			qmListener->addAction(m_listenerVolumeSlider.get());
			qmListener->addSeparator();
		}

		if (cContextChannel) {
			qmListener->addAction(qaChannelListen);
			qaChannelListen->setChecked(
				Global::get().channelListenerManager->isListening(Global::get().uiSession, cContextChannel->iId));
		}
	} else {
		qmListener->addAction(qaEmpty);
	}
}

void MainWindow::on_qaUserMute_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	MumbleProto::UserState mpus;
	mpus.set_session(p->uiSession);
	if (p->bMute || p->bSuppress) {
		if (p->bMute)
			mpus.set_mute(false);
		if (p->bSuppress)
			mpus.set_suppress(false);
	} else {
		mpus.set_mute(true);
	}
	Global::get().sh->sendMessage(mpus);
}

void MainWindow::on_qaUserLocalMute_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p) {
		return;
	}

	bool muted = qaUserLocalMute->isChecked();

	p->setLocalMute(muted);
	if (!p->qsHash.isEmpty()) {
		Global::get().db->setLocalMuted(p->qsHash, muted);
	} else {
		logChangeNotPermanent(QObject::tr("Local Mute"), p);
	}
}

void MainWindow::on_qaUserLocalIgnore_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p) {
		return;
	}

	bool ignored = qaUserLocalIgnore->isChecked();

	p->setLocalIgnore(ignored);
	if (!p->qsHash.isEmpty()) {
		Global::get().db->setLocalIgnored(p->qsHash, ignored);
	} else {
		logChangeNotPermanent(QObject::tr("Ignore Messages"), p);
	}
}

void MainWindow::on_qaUserLocalIgnoreTTS_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p) {
		return;
	}

	bool ignoredTTS = qaUserLocalIgnoreTTS->isChecked();

	p->setLocalIgnoreTTS(ignoredTTS);
	if (!p->qsHash.isEmpty()) {
		Global::get().db->setLocalIgnoredTTS(p->qsHash, ignoredTTS);
	} else {
		logChangeNotPermanent(QObject::tr("Disable Text-To-Speech"), p);
	}
}

void MainWindow::on_qaUserDeaf_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	MumbleProto::UserState mpus;
	mpus.set_session(p->uiSession);
	mpus.set_deaf(!p->bDeaf);
	Global::get().sh->sendMessage(mpus);
}

void MainWindow::on_qaSelfPrioritySpeaker_triggered() {
	toggleSelfPrioritySpeaker();
}

void MainWindow::on_qaUserPrioritySpeaker_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	MumbleProto::UserState mpus;
	mpus.set_session(p->uiSession);
	mpus.set_priority_speaker(!p->bPrioritySpeaker);
	Global::get().sh->sendMessage(mpus);
}

void MainWindow::on_qaUserRegister_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	unsigned int session = p->uiSession;

	QMessageBox::StandardButton result;

	if (session == Global::get().uiSession)
		result = QMessageBox::question(
			this, tr("Register yourself as %1").arg(p->qsName),
			tr("<p>You are about to register yourself on this server. This action cannot be undone, and your username "
			   "cannot be changed once this is done. You will forever be known as '%1' on this server.</p><p>Are you "
			   "sure you want to register yourself?</p>")
				.arg(p->qsName.toHtmlEscaped()),
			QMessageBox::Yes | QMessageBox::No);
	else
		result = QMessageBox::question(
			this, tr("Register user %1").arg(p->qsName),
			tr("<p>You are about to register %1 on the server. This action cannot be undone, the username cannot be "
			   "changed, and as a registered user, %1 will have access to the server even if you change the server "
			   "password.</p><p>From this point on, %1 will be authenticated with the certificate currently in "
			   "use.</p><p>Are you sure you want to register %1?</p>")
				.arg(p->qsName.toHtmlEscaped()),
			QMessageBox::Yes | QMessageBox::No);

	if (result == QMessageBox::Yes) {
		p = ClientUser::get(session);
		if (!p)
			return;
		Global::get().sh->registerUser(p->uiSession);
	}
}

void MainWindow::on_qaUserFriendAdd_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	Global::get().db->addFriend(p->qsName, p->qsHash);
	pmModel->setFriendName(p, p->qsName);
}

void MainWindow::on_qaUserFriendUpdate_triggered() {
	on_qaUserFriendAdd_triggered();
}

void MainWindow::on_qaUserFriendRemove_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p)
		return;

	Global::get().db->removeFriend(p->qsHash);
	pmModel->setFriendName(p, QString());
}

void MainWindow::on_qaUserKick_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p) {
		return;
	}

	unsigned int session = p->uiSession;

	bool ok;
	QString reason = QInputDialog::getText(this, tr("Kicking user %1").arg(p->qsName), tr("Enter reason"),
										   QLineEdit::Normal, QString(), &ok);

	p = ClientUser::get(session);
	if (!p) {
		return;
	}

	if (ok) {
		Global::get().sh->kickUser(p->uiSession, reason);
	}
}

void MainWindow::on_qaUserBan_triggered() {
	ClientUser *p = getContextMenuUser();
	if (!p) {
		return;
	}

	BanDialog *banDialog = new BanDialog(*p, this);
	banDialog->show();
}

void MainWindow::on_qaUserTextMessage_triggered() {
	ClientUser *p = getContextMenuUser();

	if (!p)
		return;

	openTextMessageDialog(p);
}

void MainWindow::openTextMessageDialog(ClientUser *p) {
	QPointer<ClientUser> recipient(p);

	::TextMessage *texm = new ::TextMessage(this, tr("Sending message to %1").arg(p->qsName));
	int res             = texm->exec();

	// Never send to a recycled session after a disconnect.
	if (recipient && ClientUser::get(recipient->uiSession) == recipient.data() && res == QDialog::Accepted) {
		QString msg = texm->message();

		if (!msg.isEmpty()) {
			Global::get().sh->sendUserTextMessage(p->uiSession, msg);
			Global::get().l->log(Log::TextMessage,
								 tr("To %1: %2").arg(Log::formatClientUser(p, Log::Target), texm->message()),
								 tr("Message to %1").arg(p->qsName), true);
		}
	}
	delete texm;
}

void MainWindow::on_qaUserLocalNickname_triggered() {
	ClientUser *p = getContextMenuUser();

	if (!p)
		return;

	openUserLocalNicknameDialog(*p);
}

void MainWindow::openUserLocalNicknameDialog(const ClientUser &p) {
	unsigned int session = p.uiSession;
	UserLocalNicknameDialog::present(session, qmUserNicknameTracker, this);
}

void MainWindow::on_qaUserCommentView_triggered() {
	ClientUser *p = getContextMenuUser();
	// This has to be done here because UserModel could've set it.
	cuContextUser.clear();

	if (!p)
		return;

	if (!p->qbaCommentHash.isEmpty() && p->qsComment.isEmpty()) {
		p->qsComment = QString::fromUtf8(Global::get().db->blob(p->qbaCommentHash));
		if (p->qsComment.isEmpty()) {
			pmModel->uiSessionComment = ~(p->uiSession);
			MumbleProto::RequestBlob mprb;
			mprb.add_session_comment(p->uiSession);
			Global::get().sh->sendMessage(mprb);
			return;
		}
	}

	pmModel->seenComment(pmModel->index(p));

	::TextMessage *texm = new ::TextMessage(this, tr("View comment on user %1").arg(p->qsName));

	texm->rteMessage->setText(p->qsComment, true);
	texm->setAttribute(Qt::WA_DeleteOnClose, true);
	texm->show();
}

void MainWindow::on_qaUserCommentReset_triggered() {
	ClientUser *p = getContextMenuUser();

	if (!p)
		return;

	unsigned int session = p->uiSession;

	int ret = QMessageBox::question(
		this, QLatin1String("Mumble"),
		tr("Are you sure you want to reset the comment of user %1?").arg(p->qsName.toHtmlEscaped()), QMessageBox::Yes,
		QMessageBox::No);
	if (ret == QMessageBox::Yes) {
		Global::get().sh->setUserComment(session, QString());
	}
}

void MainWindow::on_qaUserTextureReset_triggered() {
	ClientUser *p = getContextMenuUser();

	if (!p)
		return;

	unsigned int session = p->uiSession;

	int ret = QMessageBox::question(
		this, QLatin1String("Mumble"),
		tr("Are you sure you want to reset the avatar of user %1?").arg(p->qsName.toHtmlEscaped()), QMessageBox::Yes,
		QMessageBox::No);
	if (ret == QMessageBox::Yes) {
		Global::get().sh->setUserTexture(session, QByteArray());
	}
}

void MainWindow::on_qaUserInformation_triggered() {
	ClientUser *p = getContextMenuUser();

	if (!p)
		return;

	Global::get().sh->requestUserStats(p->uiSession, false);
}

void MainWindow::on_qaQuit_triggered() {
	forceQuit = true;
	this->close();
}

void MainWindow::sendChatbarText(QString qsText, bool plainText) {
	if (plainText) {
		// Escape HTML, unify line endings, then convert spaces to non-breaking ones to prevent multiple
		// simultaneous ones from being collapsed into one (as a normal HTML renderer does).
		qsText = qsText.toHtmlEscaped()
					 .replace("\r\n", "\n")
					 .replace("\r", "\n")
					 .replace("\n", "<br>")
					 .replace(" ", "&nbsp;");
	} else {
		// Markdown::markdownToHTML also takes care of replacing line breaks (\n) with the respective
		// HTML code <br/>. Therefore if Markdown support is ever going to be removed from this
		// function, this job has to be done explicitly as otherwise line breaks won't be shown on
		// the receiving end of this text message.
		qsText = Markdown::markdownToHTML(qsText);
	}

	sendChatbarMessage(qsText);

	qteChat->clear();
}

void MainWindow::sendChatbarMessage(QString qsMessage) {
	if (Global::get().uiSession == 0)
		return; // Check if text & connection is available

	ClientUser *p = pmModel->getUser(qtvUsers->currentIndex());
	Channel *c    = pmModel->getChannel(qtvUsers->currentIndex());

	if (!Global::get().s.bChatBarUseSelection || !p || p->uiSession == Global::get().uiSession) {
		// Channel message
		if (!Global::get().s.bChatBarUseSelection || !c) // If no channel selected fallback to current one
			c = ClientUser::get(Global::get().uiSession)->cChannel;

		Global::get().sh->sendChannelTextMessage(c->iId, qsMessage, false);
		Global::get().l->log(Log::TextMessage, tr("To %1: %2").arg(Log::formatChannel(c), qsMessage),
							 tr("Message to channel %1").arg(c->qsName), true, {}, false, 0, c->iId);
	} else {
		// User message
		Global::get().sh->sendUserTextMessage(p->uiSession, qsMessage);
		Global::get().l->log(Log::TextMessage, tr("To %1: %2").arg(Log::formatClientUser(p, Log::Target), qsMessage),
							 tr("Message to %1").arg(p->qsName), true);
	}
}

/// Handles Backtab/Shift-Tab for qteChat, which allows
/// users to move focus to the previous widget in
/// MainWindow.
void MainWindow::on_qteChat_backtabPressed() {
	focusPreviousChild();
}

void MainWindow::on_qteChat_ctrlSpacePressed() {
	autocompleteUsername();
}

void MainWindow::on_qteChat_tabPressed() {
	// Only autocomplete the username, if the user entered text starts with a "@".
	// Otherwise TAB should be reserved for accessible keyboard navigation.
	QString currentText = qteChat->toPlainText();
	if (currentText.startsWith("@")) {
		currentText.remove(0, 1);

		qteChat->clear();
		QTextCursor tc = qteChat->textCursor();
		tc.insertText(currentText);
		qteChat->setTextCursor(tc);

		autocompleteUsername();
		return;
	}

	focusNextMainWidget();
}

void MainWindow::autocompleteUsername() {
	unsigned int res = qteChat->completeAtCursor();
	if (res == 0) {
		return;
	}
	qtvUsers->setCurrentIndex(pmModel->index(ClientUser::get(res)));
}

void MainWindow::on_qmConfig_aboutToShow() {
	// Don't remove the config, as that messes up OSX.
	for (QAction *a : qmConfig->actions()) {
		if (a != qaConfigDialog) {
			qmConfig->removeAction(a);
		}
	}
	qmConfig->addAction(qaAudioWizard);
	qmConfig->addAction(qaConfigCert);
	qmConfig->addSeparator();
	qaAudioTTS->setChecked(Global::get().s.bTTS);
	qmConfig->addAction(qaAudioTTS);
	qmConfig->addSeparator();
	qmConfig->addAction(qaConfigMinimal);
	qmConfig->addAction(qaFilterToggle);

	qaTalkingUIToggle->setChecked(Global::get().talkingUI && Global::get().talkingUI->isVisible());

	qmConfig->addAction(qaTalkingUIToggle);
	if (Global::get().s.bMinimalView)
		qmConfig->addAction(qaConfigHideFrame);
}

void MainWindow::qmChannel_aboutToShow() {
	Channel *c = getContextMenuTargets().channel;

	qmChannel->clear();

	if (c && c->iId != ClientUser::get(Global::get().uiSession)->cChannel->iId) {
		qmChannel->addAction(qaChannelJoin);
	}

	if (c && Global::get().sh && Global::get().sh->m_version >= Version::fromComponents(1, 4, 0)) {
		// If the server's version is less than 1.4, the listening feature is not supported yet
		// and thus it doesn't make sense to show the action for it
		qmChannel->addAction(qaChannelListen);
		qaChannelListen->setChecked(Global::get().channelListenerManager->isListening(Global::get().uiSession, c->iId));
	}

	qmChannel->addSeparator();

	qmChannel->addAction(qaChannelAdd);
	qmChannel->addAction(qaChannelACL);
	qmChannel->addAction(qaChannelRemove);
	qmChannel->addSeparator();
	qmChannel->addAction(qaChannelLink);
	qmChannel->addAction(qaChannelUnlink);
	qmChannel->addAction(qaChannelUnlinkAll);
	qmChannel->addSeparator();
	qmChannel->addAction(qaChannelCopyURL);
	qmChannel->addAction(qaChannelSendMessage);

	if (c && !c->cParent && Global::get().uiSession) {
		qmChannel->addSeparator();
		auto *leave = qmChannel->addAction(qaServerDisconnect->icon(), tr("Leave server"));
		connect(leave, &QAction::triggered, qaServerDisconnect, &QAction::trigger);
	}

	// hiding the root is nonsense
	if (c && c->cParent) {
		qmChannel->addSeparator();
		qmChannel->addAction(qaChannelHide);
		qmChannel->addAction(qaChannelPin);
	}

#ifndef Q_OS_MACOS
	if (Global::get().s.bMinimalView) {
		qmChannel->addSeparator();
		qmChannel->addMenu(qmServer);
		qmChannel->addMenu(qmSelf);
		qmChannel->addMenu(qmConfig);
		qmChannel->addMenu(qmHelp);
	}
#endif

	if (!qlChannelActions.isEmpty()) {
		qmChannel->addSeparator();
		for (QAction *a : qlChannelActions) {
			qmChannel->addAction(a);
		}
	}

	bool add, remove, acl, link, unlink, unlinkall, msg;
	add = remove = acl = link = unlink = unlinkall = msg = false;

	if (Global::get().uiSession != 0) {
		add = true;
		acl = true;
		msg = true;

		Channel *home = ClientUser::get(Global::get().uiSession)->cChannel;

		if (c && c->iId != 0) {
			remove = true;
		}
		if (!c) {
			c = Channel::get(ROOT_CHANNEL_ID);
		}
		unlinkall = (home->qhLinks.count() > 0);
		if (home != c) {
			if (c->allLinks().contains(home)) {
				unlink = true;
			} else {
				link = true;
			}
		}
	}

	if (c) {
		qaChannelHide->setChecked(c->m_filterMode == ChannelFilterMode::HIDE);
		qaChannelPin->setChecked(c->m_filterMode == ChannelFilterMode::PIN);
	}

	qaChannelAdd->setEnabled(add);
	qaChannelRemove->setEnabled(remove);
	qaChannelACL->setEnabled(acl);
	qaChannelLink->setEnabled(link);
	qaChannelUnlink->setEnabled(unlink);
	qaChannelUnlinkAll->setEnabled(unlinkall);
	qaChannelSendMessage->setEnabled(msg);
	updateMenuPermissions();
}

void MainWindow::on_qaChannelJoin_triggered() {
	Channel *c = getContextMenuChannel();

	if (c) {
		Global::get().sh->joinChannel(Global::get().uiSession, c->iId);
	}
}

void MainWindow::on_qaUserJoin_triggered() {
	const ClientUser *user = getContextMenuUser();

	if (user) {
		const Channel *channel = user->cChannel;

		if (channel) {
			Global::get().sh->joinChannel(Global::get().uiSession, channel->iId);
		}
	}
}

void MainWindow::on_qaUserMove_triggered() {
	const ClientUser *user = getContextMenuUser();

	if (user) {
		const Channel *channel = ClientUser::get(Global::get().uiSession)->cChannel;

		if (channel) {
			Global::get().sh->joinChannel(user->uiSession, channel->iId);
		}
	}
}

void MainWindow::on_qaChannelListen_triggered() {
	Channel *c = getContextMenuChannel();

	if (c) {
		if (qaChannelListen->isChecked()) {
			Global::get().sh->startListeningToChannel(c->iId);
		} else {
			Global::get().sh->stopListeningToChannel(c->iId);
		}
	}
}

void MainWindow::on_qaChannelHide_triggered() {
	Channel *c = getContextMenuChannel();

	if (c) {
		UserModel *um = static_cast< UserModel * >(qtvUsers->model());
		if (qaChannelHide->isChecked()) {
			c->setFilterMode(ChannelFilterMode::HIDE);
		} else {
			c->setFilterMode(ChannelFilterMode::NORMAL);
		}
		um->forceVisualUpdate(c);
	}
}

void MainWindow::on_qaChannelPin_triggered() {
	Channel *c = getContextMenuChannel();

	if (c) {
		UserModel *um = static_cast< UserModel * >(qtvUsers->model());
		if (qaChannelPin->isChecked()) {
			c->setFilterMode(ChannelFilterMode::PIN);
		} else {
			c->setFilterMode(ChannelFilterMode::NORMAL);
		}
		um->forceVisualUpdate(c);
	}
}

void MainWindow::on_qaChannelAdd_triggered() {
	Channel *c = getContextMenuChannel();
	if (aclEdit) {
		aclEdit->reject();
		delete aclEdit;
		aclEdit = nullptr;
	}

	aclEdit = new ACLEditor(c ? c->iId : 0, this);
	if (c && (c->uiPermissions & ChanACL::Cached) && !(c->uiPermissions & (ChanACL::Write | ChanACL::MakeChannel))) {
		aclEdit->qcbChannelTemporary->setEnabled(false);
		aclEdit->qcbChannelTemporary->setChecked(true);
	}

	aclEdit->show();
}

void MainWindow::on_qaChannelRemove_triggered() {
	int ret;
	Channel *c = getContextMenuChannel();
	if (!c)
		return;

	unsigned int id = c->iId;

	ret = QMessageBox::question(
		this, QLatin1String("Mumble"),
		tr("Are you sure you want to delete %1 and all its sub-channels?").arg(c->qsName.toHtmlEscaped()),
		QMessageBox::Yes, QMessageBox::No);

	c = Channel::get(id);
	if (!c)
		return;

	if (ret == QMessageBox::Yes) {
		Global::get().sh->removeChannel(c->iId);
	}
}

void MainWindow::on_qaChannelACL_triggered() {
	Channel *c = getContextMenuChannel();
	if (!c)
		c = Channel::get(ROOT_CHANNEL_ID);
	unsigned int id = c->iId;

	if (!c->qbaDescHash.isEmpty() && c->qsDesc.isEmpty()) {
		c->qsDesc = QString::fromUtf8(Global::get().db->blob(c->qbaDescHash));
		if (c->qsDesc.isEmpty()) {
			MumbleProto::RequestBlob mprb;
			mprb.add_channel_description(id);
			Global::get().sh->sendMessage(mprb);
		}
	}

	Global::get().sh->requestACL(id);

	if (aclEdit) {
		aclEdit->reject();
		delete aclEdit;
		aclEdit = nullptr;
	}
}

void MainWindow::on_qaChannelLink_triggered() {
	Channel *c = ClientUser::get(Global::get().uiSession)->cChannel;
	Channel *l = getContextMenuChannel();
	if (!l)
		l = Channel::get(ROOT_CHANNEL_ID);

	Global::get().sh->addChannelLink(c->iId, l->iId);
}

void MainWindow::on_qaChannelUnlink_triggered() {
	Channel *c = ClientUser::get(Global::get().uiSession)->cChannel;
	Channel *l = getContextMenuChannel();
	if (!l)
		l = Channel::get(ROOT_CHANNEL_ID);

	Global::get().sh->removeChannelLink(c->iId, l->iId);
}

void MainWindow::on_qaChannelUnlinkAll_triggered() {
	Channel *c = ClientUser::get(Global::get().uiSession)->cChannel;

	MumbleProto::ChannelState mpcs;
	mpcs.set_channel_id(c->iId);
	for (Channel *l : c->qsPermLinks) {
		mpcs.add_links_remove(l->iId);
	}
	Global::get().sh->sendMessage(mpcs);
}

void MainWindow::on_qaChannelSendMessage_triggered() {
	Channel *c = getContextMenuChannel();

	if (!c)
		return;

	unsigned int id = c->iId;

	::TextMessage *texm = new ::TextMessage(this, tr("Sending message to channel %1").arg(c->qsName), true);
	int res             = texm->exec();

	c = Channel::get(id);

	if (c && (res == QDialog::Accepted)) {
		Global::get().sh->sendChannelTextMessage(id, texm->message(), texm->bTreeMessage);

		if (texm->bTreeMessage)
			Global::get().l->log(Log::TextMessage, tr("To %1 (Tree): %2").arg(Log::formatChannel(c), texm->message()),
								 tr("Message to tree %1").arg(c->qsName), true);
		else
			Global::get().l->log(Log::TextMessage, tr("To %1: %2").arg(Log::formatChannel(c), texm->message()),
								 tr("Message to channel %1").arg(c->qsName), true, {}, false, 0, c->iId);
	}
	delete texm;
}

void MainWindow::on_qaChannelCopyURL_triggered() {
	Channel *c = getContextMenuChannel();
	QString host, uname, pw, channel;
	unsigned short port;

	if (!c)
		return;

	Global::get().sh->getConnectionInfo(host, port, uname, pw);
	// walk back up the channel list to build the URL.
	while (c->cParent) {
		channel.prepend(c->qsName);
		channel.prepend(QLatin1String("/"));
		c = c->cParent;
	}

	QApplication::clipboard()->setMimeData(ServerItem::toMimeData(c->qsName, host, port, channel),
										   QClipboard::Clipboard);
}

/**
 * This function updates the UI according to the permission of the user in the current channel.
 * If possible the permissions are fetched from a cache. Otherwise they are requested by the server
 * via a PermissionQuery call (whose reply updates the cache and calls this function again).
 * @see MainWindow::msgPermissionQuery(const MumbleProto::PermissionQuery &msg)
 */
void MainWindow::updateMenuPermissions() {
	ContextMenuTarget target = getContextMenuTargets();

	ChanACL::Permissions p =
		target.channel ? static_cast< ChanACL::Permissions >(target.channel->uiPermissions) : ChanACL::None;

	if (target.channel && !p) {
		Global::get().sh->requestChannelPermissions(target.channel->iId);
		if (target.channel->iId == 0)
			p = Global::get().pPermissions;
		else
			p = ChanACL::All;

		target.channel->uiPermissions = p;
	}

	ClientUser *user           = Global::get().uiSession ? ClientUser::get(Global::get().uiSession) : nullptr;
	Channel *homec             = user ? user->cChannel : nullptr;
	ChanACL::Permissions homep = homec ? static_cast< ChanACL::Permissions >(homec->uiPermissions) : ChanACL::None;
	bool isCurrentChannel      = target.channel && homec == target.channel;

	if (homec && !homep) {
		Global::get().sh->requestChannelPermissions(homec->iId);
		if (homec->iId == 0)
			homep = Global::get().pPermissions;
		else
			homep = ChanACL::All;

		homec->uiPermissions = homep;
	}

	if (target.user) {
		qaUserMute->setEnabled(p & (ChanACL::Write | ChanACL::MuteDeafen)
							   && ((target.user != user) || target.user->bMute || target.user->bSuppress));
		qaUserDeaf->setEnabled(p & (ChanACL::Write | ChanACL::MuteDeafen)
							   && ((target.user != user) || target.user->bDeaf));
		qaUserPrioritySpeaker->setEnabled(p & (ChanACL::Write | ChanACL::MuteDeafen));
		qaUserTextMessage->setEnabled(p & (ChanACL::Write | ChanACL::TextMessage));
		qaUserInformation->setEnabled((Global::get().pPermissions & (ChanACL::Write | ChanACL::Register))
									  || (p & (ChanACL::Write | ChanACL::Enter)) || (target.user == user));
	} else {
		qaUserMute->setEnabled(false);
		qaUserDeaf->setEnabled(false);
		qaUserPrioritySpeaker->setEnabled(false);
		qaUserTextMessage->setEnabled(false);
		qaUserInformation->setEnabled(false);
	}

	qaChannelJoin->setEnabled(p & (ChanACL::Write | ChanACL::Enter));

	qaChannelAdd->setEnabled(p & (ChanACL::Write | ChanACL::MakeChannel | ChanACL::MakeTempChannel));
	qaChannelRemove->setEnabled(p & ChanACL::Write);
	qaChannelACL->setEnabled((p & ChanACL::Write) || (Global::get().pPermissions & ChanACL::Write));

	qaChannelLink->setEnabled(!isCurrentChannel && (p & (ChanACL::Write | ChanACL::LinkChannel))
							  && (homep & (ChanACL::Write | ChanACL::LinkChannel)));
	qaChannelUnlink->setEnabled(
		!isCurrentChannel
		&& ((p & (ChanACL::Write | ChanACL::LinkChannel)) || (homep & (ChanACL::Write | ChanACL::LinkChannel))));
	qaChannelUnlinkAll->setEnabled(p & (ChanACL::Write | ChanACL::LinkChannel));
	qaChannelCopyURL->setEnabled(target.channel);
	qaChannelSendMessage->setEnabled(p & (ChanACL::Write | ChanACL::TextMessage));
	qaChannelHide->setEnabled(target.channel);
	qaChannelPin->setEnabled(target.channel);

	bool chatBarEnabled = false;
	if (Global::get().uiSession) {
		if (Global::get().s.bChatBarUseSelection && (target.channel || target.user)) {
			chatBarEnabled = p & (ChanACL::Write | ChanACL::TextMessage);
		} else if (homec) {
			chatBarEnabled = homep & (ChanACL::Write | ChanACL::TextMessage);
		}
	}
	qteChat->setEnabled(chatBarEnabled);
}

void MainWindow::resizeEvent(QResizeEvent *event) {
	QMainWindow::resizeEvent(event);
	if (m_layoutReady) {
		updateCompactLayout();
	}
}

void MainWindow::updateCompactLayout() {
	const bool normal  = !Global::get().s.bMinimalView;
	const bool sidebar = normal && Global::get().s.bSidebarLayout;
	const bool compact = sidebar && width() < ChannelSidebar::CompactWidth;
	m_titleBar->setCompact(compact);
	m_pages->setMaximumWidth(sidebar && !compact && !m_browser ? 380 : QWIDGETSIZE_MAX);
	if (m_browser) {
		qdwLog->hide();
		qdwChat->hide();
		return;
	}
	const bool changed = m_compact != compact;
	if (changed) {
		m_sidebar->setProfileAtTop(compact);
		qtvUsers->setProfileClearance(normal && !compact ? ChannelSidebar::ProfileClearance : 0);
	}
	m_compact = compact;
#ifdef USE_VIDEO
	if (changed && compact) {
		const QSignalBlocker blocker(m_contentTabs);
		m_contentTabs->setCurrentIndex(m_serverVideo && (!m_videoPreview->isHidden() || m_videoPreview->isSharing()) ? 1 : 0);
	}
	const bool showTabs = compact && m_serverVideo;
	const bool folded   = showTabs && m_divider->folded();
	if (m_contentTabs->property("folded").toBool() != folded) {
		m_contentTabs->setProperty("folded", folded);
		m_contentTabs->setStyleSheet(PanelStyle::contentTabs(folded));
	}
	if (m_contentTabs->property("attached").toBool() != showTabs) {
		m_contentTabs->setProperty("attached", showTabs);
		qteLog->setStyleSheet(sidebar ? PanelStyle::chat(false, showTabs) : QString());
		m_videoPreview->setStyleSheet(showTabs
			? QStringLiteral("QWidget#VideoPreview { background:palette(base); border-bottom-left-radius:10px; "
							 "border-bottom-right-radius:10px; }")
			: QStringLiteral("QWidget#VideoPreview { background:palette(base); border-radius:10px; }"));
	}
	const bool video  = m_serverVideo && compact && !folded && m_contentTabs->currentIndex() == 1;
	m_contentTabs->setVisible(showTabs);
	m_videoSplitter->setCollapsible(0, !compact);
	m_videoPreview->setPanelSuspended(compact && !video);
	m_videoPreview->setGridFolded(!compact && m_desktopVideoFolded);
	if (changed && m_desktopVideoFolded)
		m_videoSplitter->setSizes({ compact ? 1 : 0, 1 });
	if (video || (changed && !compact && m_serverVideo))
		m_videoPreview->showStreamOffers();
	// The compact divider owns the combined height of the log and composer.
	// Keep the editor inside the same dock so switching tabs cannot move it.
	if (compact && qdwChat->widget() == qteChat) {
		qdwChat->setWidget(nullptr);
		qdwLog->widget()->layout()->addWidget(qteChat);
		qteChat->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	} else if (!compact && qdwChat->widget() != qteChat) {
		qdwLog->widget()->layout()->removeWidget(qteChat);
		qdwChat->setWidget(qteChat);
		qteChat->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::MinimumExpanding);
	}
	const bool placeholder = video && m_videoPreview->isHidden();
	m_videoHint->setVisible(m_serverVideo && placeholder);
	qteLog->setVisible(!video && !folded);
	qteChat->setVisible(!video && !folded);
	m_videoSplitter->setVisible(!folded && !placeholder);
	m_divider->applyHeight(showTabs, video && !placeholder ? m_videoPreview->minimumHeight() : 110);
#endif
	m_sidebar->setMaximumWidth(sidebar && !compact ? 380 : QWIDGETSIZE_MAX);
	if (sidebar) {
		const auto area      = compact ? Qt::BottomDockWidgetArea : Qt::RightDockWidgetArea;
		const bool moveDocks = dockWidgetArea(qdwLog) != area;
		if (moveDocks) {
			addDockWidget(area, qdwLog);
			splitDockWidget(qdwLog, qdwChat, Qt::Vertical);
		}
		qdwLog->show();
#ifdef USE_VIDEO
		qdwChat->setVisible(!compact);
#else
		qdwChat->show();
		if (compact) {
			resizeDocks({ qdwLog }, { qMax(1, height() / 2 - qdwChat->sizeHint().height()) }, Qt::Vertical);
		}
#endif
		if (!compact && (changed || moveDocks)) {
			resizeDocks({ qdwLog }, { width() - 320 }, Qt::Horizontal);
		}
	}
}

void MainWindow::updateSidebarAvatar() {
	ClientUser *user = ClientUser::get(Global::get().uiSession);
	m_sidebar->setAvatar(user ? pmModel->avatarFor(user) : QIcon());
}

void MainWindow::updateSidebar() {
	const ClientUser *user = ClientUser::get(Global::get().uiSession);
	if (user) {
		m_sidebar->setUser(user->qsName, user->cChannel ? (user->cChannel->iId == mumble::ROOT_CHANNEL_ID ? UserModel::serverTitle() : user->cChannel->qsName) : tr("Connected"));
	} else {
		m_sidebar->setUser(Global::get().s.qsUsername.isEmpty() ? tr("You") : Global::get().s.qsUsername,
						   tr("Disconnected"));
	}
}

void MainWindow::userStateChanged() {
	updateSidebar();
	updateSidebarAvatar();
	emit talkingStatusChanged();

	ClientUser *user = ClientUser::get(Global::get().uiSession);
	if (!user) {
		Global::get().bAttenuateOthers              = false;
		Global::get().prioritySpeakerActiveOverride = false;

		return;
	}

	switch (user->tsState) {
		case Settings::Talking:
		case Settings::Whispering:
		case Settings::Shouting:
			Global::get().bAttenuateOthers = Global::get().s.bAttenuateOthersOnTalk;

			Global::get().prioritySpeakerActiveOverride =
				Global::get().s.bAttenuateUsersOnPrioritySpeak && user->bPrioritySpeaker;

			break;
		case Settings::Passive:
		case Settings::MutedTalking:
		default:
			Global::get().bAttenuateOthers              = false;
			Global::get().prioritySpeakerActiveOverride = false;
			break;
	}
}

void MainWindow::on_channelStateChanged(Channel *channel, bool forceUpdateTree) {
	if (channel == pmModel->getChannel(qtvUsers->currentIndex())) {
		updateChatBar();
	}

	if (forceUpdateTree) {
		pmModel->forceVisualUpdate();
	}
}

void MainWindow::on_qaAudioReset_triggered() {
	AudioInputPtr ai = Global::get().ai;
	if (ai)
		ai->bResetProcessor = true;
}

void MainWindow::on_qaFilterToggle_triggered() {
	Global::get().s.bFilterActive = qaFilterToggle->isChecked();
	if (!Global::get().s.bFilterActive) {
		qtvUsers->setAccessibleName(tr("Channels and users"));
	} else {
		qtvUsers->setAccessibleName(tr("Filtered channels and users"));
	}
	updateUserModel();
}

void MainWindow::on_qaAudioMute_triggered() {
	if (Global::get().bInAudioWizard) {
		qaAudioMute->setChecked(!qaAudioMute->isChecked());
		return;
	}

	AudioInputPtr ai = Global::get().ai;
	if (ai)
		ai->tIdle.restart();

	Global::get().s.bMute = qaAudioMute->isChecked();

	if (!Global::get().s.bMute && Global::get().s.bDeaf) {
		Global::get().s.bDeaf = false;
		qaAudioDeaf->setChecked(false);
		Global::get().l->log(Log::SelfUndeaf, tr("Unmuted and undeafened."));
	} else if (!Global::get().s.bMute) {
		Global::get().l->log(Log::SelfUnmute, tr("Unmuted."));
	} else {
		Global::get().l->log(Log::SelfMute, tr("Muted."));
	}

	if (Global::get().sh) {
		Global::get().sh->setSelfMuteDeafState(Global::get().s.bMute, Global::get().s.bDeaf);
	}

	updateAudioToolTips();
	emit talkingStatusChanged();
}

void MainWindow::setAudioMute(bool mute) {
	// Pretend the user pushed the button manually
	qaAudioMute->setChecked(mute);
	qaAudioMute->triggered(mute);
}

void MainWindow::on_qaAudioDeaf_triggered() {
	if (Global::get().bInAudioWizard) {
		qaAudioDeaf->setChecked(!qaAudioDeaf->isChecked());
		return;
	}

	if (!qaAudioDeaf->isChecked() && Global::get().s.unmuteOnUndeaf) {
		qaAudioDeaf->setChecked(true);
		qaAudioMute->setChecked(false);
		on_qaAudioMute_triggered();
		return;
	}

	AudioInputPtr ai = Global::get().ai;
	if (ai)
		ai->tIdle.restart();

	Global::get().s.bDeaf = qaAudioDeaf->isChecked();

	if (Global::get().s.bDeaf && !Global::get().s.bMute) {
		Global::get().s.unmuteOnUndeaf = true;
		Global::get().s.bMute          = true;
		qaAudioMute->setChecked(true);
		Global::get().l->log(Log::SelfDeaf, tr("Muted and deafened."));
	} else if (Global::get().s.bDeaf) {
		Global::get().l->log(Log::SelfDeaf, tr("Deafened."));
		Global::get().s.unmuteOnUndeaf = false;
	} else {
		Global::get().l->log(Log::SelfUndeaf, tr("Undeafened."));
	}

	if (Global::get().sh) {
		Global::get().sh->setSelfMuteDeafState(Global::get().s.bMute, Global::get().s.bDeaf);
	}

	updateAudioToolTips();
	emit talkingStatusChanged();
}

void MainWindow::setAudioDeaf(bool deaf) {
	// Pretend the user pushed the button manually
	qaAudioDeaf->setChecked(deaf);
	qaAudioDeaf->triggered(deaf);
}

void MainWindow::on_qaRecording_triggered() {
	recording();
}

void MainWindow::on_qaAudioTTS_triggered() {
	enableAudioTTS(qaAudioTTS->isChecked());
}

void MainWindow::on_qaAudioStats_triggered() {
	openAudioStatsDialog();
}

void MainWindow::on_qaAudioUnlink_triggered() {
	Global::get().pluginManager->unlinkPositionalData();
}

void MainWindow::on_qaConfigDialog_triggered() {
	openConfigDialog();
}

void MainWindow::on_qaConfigMinimal_triggered() {
	// Finish dispatching the menu action before moving the menu bar or
	// changing the platform window. The title bar owns the compact popup.
	QTimer::singleShot(0, this, [this]() {
		if (Global::get().s.bMinimalView != qaConfigMinimal->isChecked()) {
			Global::get().s.bMinimalView = qaConfigMinimal->isChecked();
			updateWindowTitle();
			setupView();
			showServerBrowser();
		}
	});
}

void MainWindow::on_qaConfigHideFrame_triggered() {
	Global::get().s.bHideFrame = qaConfigHideFrame->isChecked();
	setupView(false);
}

void MainWindow::on_qaConfigCert_triggered() {
	openCertWizardDialog();
}

void MainWindow::on_qaAudioWizard_triggered() {
	openAudioWizardDialog();
}

void MainWindow::on_qaDeveloperConsole_triggered() {
	Global::get().c->show();
}

void MainWindow::on_qaPositionalAudioViewer_triggered() {
	if (m_paViewer) {
		m_paViewer->raise();
	} else {
		m_paViewer = std::make_unique< PositionalAudioViewer >(this);
		connect(m_paViewer.get(), &PositionalAudioViewer::finished, this, [this]() { m_paViewer.reset(); });
		m_paViewer->show();
	}
}

void MainWindow::on_qaHelpWhatsThis_triggered() {
	QWhatsThis::enterWhatsThisMode();
}

void MainWindow::on_qaHelpAbout_triggered() {
	openAboutDialog();
}

void MainWindow::on_qaHelpAboutQt_triggered() {
	openAboutQtDialog();
}

void MainWindow::on_qaHelpVersionCheck_triggered() {
	versionCheck();
}

void MainWindow::on_gsMuteSelf_down(QVariant v) {
	int val = v.toInt();
	if (((val > 0) && !Global::get().s.bMute) || ((val < 0) && Global::get().s.bMute) || (val == 0)) {
		qaAudioMute->setChecked(!qaAudioMute->isChecked());
		on_qaAudioMute_triggered();
	}
}

void MainWindow::on_gsDeafSelf_down(QVariant v) {
	int val = v.toInt();
	if (((val > 0) && !Global::get().s.bDeaf) || ((val < 0) && Global::get().s.bDeaf) || (val == 0)) {
		qaAudioDeaf->setChecked(!qaAudioDeaf->isChecked());
		on_qaAudioDeaf_triggered();
	}
}

void MainWindow::on_PushToTalk_triggered(bool down, QVariant) {
	Global::get().iPrevTarget = 0;
	if (down) {
		Global::get().uiDoublePush = static_cast< quint64 >(Global::get().tDoublePush.restart().count());
		Global::get().iPushToTalk++;
	} else if (Global::get().iPushToTalk > 0) {
		QTimer::singleShot(static_cast< int >(Global::get().s.pttHold), this, SLOT(pttReleased()));
	}
}

void MainWindow::pttReleased() {
	if (Global::get().iPushToTalk > 0) {
		Global::get().iPushToTalk--;
	}
}

void MainWindow::on_PushToMute_triggered(bool down, QVariant) {
	Global::get().bPushToMute = down;
	updateUserModel();
	emit talkingStatusChanged();
}

void MainWindow::on_VolumeUp_triggered(bool down, QVariant) {
	if (down) {
		float vol = Global::get().s.fVolume + 0.1f;
		if (vol > 2.0f) {
			vol = 2.0f;
		}
		Global::get().s.fVolume = vol;
	}
}

void MainWindow::on_VolumeDown_triggered(bool down, QVariant) {
	if (down) {
		float vol = Global::get().s.fVolume - 0.1f;
		if (vol < 0.0f) {
			vol = 0.0f;
		}
		Global::get().s.fVolume = vol;
	}
}

Channel *MainWindow::mapChannel(int idx) const {
	if (!Global::get().uiSession)
		return nullptr;

	Channel *c = nullptr;

	if (idx < 0) {
		switch (idx) {
			case SHORTCUT_TARGET_ROOT:
				c = Channel::get(ROOT_CHANNEL_ID);
				break;
			case SHORTCUT_TARGET_PARENT:
			case SHORTCUT_TARGET_CURRENT:
				c = ClientUser::get(Global::get().uiSession)->cChannel;
				if (idx == SHORTCUT_TARGET_PARENT)
					c = c->cParent;
				break;
			default:
				if (idx <= SHORTCUT_TARGET_PARENT_SUBCHANNEL)
					c = pmModel->getSubChannel(ClientUser::get(Global::get().uiSession)->cChannel->cParent,
											   SHORTCUT_TARGET_PARENT_SUBCHANNEL - idx);
				else
					c = pmModel->getSubChannel(ClientUser::get(Global::get().uiSession)->cChannel,
											   SHORTCUT_TARGET_SUBCHANNEL - idx);
				break;
		}
	} else {
		c = Channel::get(static_cast< unsigned int >(idx));
	}
	return c;
}

void MainWindow::updateTarget() {
	Global::get().iPrevTarget = Global::get().iTarget;

	if (qmCurrentTargets.isEmpty()) {
		Global::get().bCenterPosition = false;
		Global::get().iTarget         = 0;
	} else {
		bool center = false;
		QList< ShortcutTarget > ql;
		for (const ShortcutTarget &st : qmCurrentTargets.keys()) {
			ShortcutTarget nt;
			center               = center || st.bForceCenter;
			nt.bUsers            = st.bUsers;
			nt.bCurrentSelection = st.bCurrentSelection;

			if (nt.bCurrentSelection) {
				Channel *c = pmModel->getSelectedChannel();
				if (c) {
					nt.bUsers    = false;
					nt.iChannel  = static_cast< int >(c->iId);
					nt.bLinks    = st.bLinks;
					nt.bChildren = st.bChildren;

					ql << nt;
				} else {
					ClientUser *user = pmModel->getSelectedUser();

					if (user) {
						nt.bUsers = true;
						nt.qlSessions << user->uiSession;

						ql << nt;
					}
				}
			} else if (st.bUsers) {
				for (const QString &hash : st.qlUsers) {
					ClientUser *p = pmModel->getUser(hash);
					if (p)
						nt.qlSessions.append(p->uiSession);
				}
				if (!nt.qlSessions.isEmpty())
					ql << nt;
			} else {
				Channel *c = mapChannel(st.iChannel);
				if (c) {
					nt.bLinks    = st.bLinks;
					nt.bChildren = st.bChildren;
					nt.iChannel  = static_cast< int >(c->iId);
					nt.qsGroup   = st.qsGroup;
					ql << nt;
				}
			}
		}
		if (ql.isEmpty()) {
			Global::get().iTarget = -1;
		} else {
			++iTargetCounter;

			int idx = qmTargets.value(ql);
			if (idx == 0) {
				// An idx of 0 means that we don't have a mapping for this shortcut yet
				// Thus we'll register it here
				QMap< int, int > qm;
				QMap< int, int >::const_iterator i;
				// We reverse the qmTargetsUse map into qm so that each key becomes a value and vice versa
				for (i = qmTargetUse.constBegin(); i != qmTargetUse.constEnd(); ++i) {
					qm.insert(i.value(), i.key());
				}

				// The reversal and the promise that when iterating over a QMap, the keys will appear sorted
				// leads to us now being able to get the next target ID as the value of the first entry in
				// the map.
				i   = qm.constBegin();
				idx = i.value();



				// Sets up a VoiceTarget (which is identified by the targetID idx) on the server for the given set
				// of ShortcutTargets
				MumbleProto::VoiceTarget mpvt;
				mpvt.set_id(static_cast< unsigned int >(idx));

				for (const ShortcutTarget &st : ql) {
					MumbleProto::VoiceTarget_Target *t = mpvt.add_targets();
					// st.bCurrentSelection has been taken care of at this point already (if it was set) so
					// we don't have to check for that here.
					if (st.bUsers) {
						for (unsigned int uisession : st.qlSessions) {
							t->add_session(uisession);
						}
					} else {
						t->set_channel_id(static_cast< unsigned int >(st.iChannel));
						if (st.bChildren)
							t->set_children(true);
						if (st.bLinks)
							t->set_links(true);
						if (!st.qsGroup.isEmpty())
							t->set_group(u8(st.qsGroup));
					}
				}
				Global::get().sh->sendMessage(mpvt);

				// Store a mapping of the list of ShortcutTargets and the used targetID
				qmTargets.insert(ql, idx);

				// Advance the iteration of qm (which contains the reverse mapping of qmTargetUse) by two.
				// Note that qmTargetUse is first populated in Messages.cpp so we will not overflow the map
				// by this.
				++i;
				++i;

				// Get the target ID for the targetID after next
				int oldidx = i.value();
				if (oldidx) {
					QHash< QList< ShortcutTarget >, int >::iterator mi;
					for (mi = qmTargets.begin(); mi != qmTargets.end(); ++mi) {
						if (mi.value() == oldidx) {
							// If we have used the targetID after next before, we clear the VoiceTarget for that
							// targetID on the server in order to be able to reuse that ID once we need it. We do
							// it 2 steps in advance as to not run into timing problems where the server might
							// receive this clearing message too late for us to recycle the ID.
							qmTargets.erase(mi);

							mpvt.Clear();
							mpvt.set_id(static_cast< unsigned int >(oldidx));
							Global::get().sh->sendMessage(mpvt);

							break;
						}
					}
				}
			}

			// This is where the magic happens. We replace the old value the used targetID was mapped to with
			// iTargetCounter. iTargetCounter is guaranteed to be bigger than any number a targetID is currently
			// mapped to in this map. This causes the mapping for the most recently used targetID to appear last
			// in the qm map the next time this function gets called. This causes targetIDs to be sorted according
			// to the time they have been assigned for the last time so that the targetID that comes last in qm will
			// be the one that has been assigned most recently. This trick turns qmTargetUse (or rather qm) into
			// something similar to a RingBuffer inside this method.
			qmTargetUse.insert(idx, iTargetCounter);
			Global::get().bCenterPosition = center;
			Global::get().iTarget         = idx;
		}
	}
}

void MainWindow::on_gsWhisper_triggered(bool down, QVariant scdata) {
	ShortcutTarget st = scdata.value< ShortcutTarget >();

	if (down) {
		if (gsJoinChannel->active()) {
			if (!st.bUsers) {
				Channel *c = mapChannel(st.iChannel);
				if (c) {
					Global::get().sh->joinChannel(Global::get().uiSession, c->iId);
				}
				return;
			}
		}

		if (gsLinkChannel->active()) {
			if (!st.bUsers) {
				Channel *c = ClientUser::get(Global::get().uiSession)->cChannel;
				Channel *l = mapChannel(st.iChannel);
				if (l) {
					if (c->qsPermLinks.contains(l)) {
						Global::get().sh->removeChannelLink(c->iId, l->iId);
					} else {
						Global::get().sh->addChannelLink(c->iId, l->iId);
					}
				}
				return;
			}
		}

		addTarget(&st);
		updateTarget();

		Global::get().iPushToTalk++;
	} else if (Global::get().iPushToTalk > 0) {
		SignalCurry *fwd = new SignalCurry(scdata, true, this);
		connect(fwd, SIGNAL(called(QVariant)), SLOT(whisperReleased(QVariant)));
		QTimer::singleShot(static_cast< int >(Global::get().s.pttHold), fwd, SLOT(call()));
	}
}

/* Add and remove ShortcutTargets from the qmCurrentTargets Map, which counts
 * the number of push-to-talk events for a given ShortcutTarget.  If this number
 * reaches 0, the ShortcutTarget is removed from qmCurrentTargets.
 */
void MainWindow::addTarget(ShortcutTarget *st) {
	if (qmCurrentTargets.contains(*st))
		qmCurrentTargets[*st] += 1;
	else
		qmCurrentTargets[*st] = 1;
}

void MainWindow::removeTarget(ShortcutTarget *st) {
	if (!qmCurrentTargets.contains(*st))
		return;

	if (qmCurrentTargets[*st] == 1)
		qmCurrentTargets.remove(*st);
	else
		qmCurrentTargets[*st] -= 1;
}

void MainWindow::on_gsCycleTransmitMode_triggered(bool down, QVariant) {
	if (down) {
		QString qsNewMode;

		switch (Global::get().s.atTransmit) {
			case Settings::Continuous:
				setTransmissionMode(Settings::VAD);
				break;
			case Settings::VAD:
				setTransmissionMode(Settings::PushToTalk);
				break;
			case Settings::PushToTalk:
				setTransmissionMode(Settings::Continuous);
				break;
		}
	}
}

void MainWindow::on_gsToggleMainWindowVisibility_triggered(bool down, QVariant) {
	if (down) {
		emit windowVisibilityToggled();
	}
}

void MainWindow::on_gsListenChannel_triggered(bool down, QVariant scdata) {
	ChannelTarget target = scdata.value< ChannelTarget >();
	const Channel *c     = Channel::get(target.channelID);

	if (down && c) {
		if (!Global::get().channelListenerManager->isListening(Global::get().uiSession, c->iId)) {
			Global::get().sh->startListeningToChannel(c->iId);
		} else {
			Global::get().sh->stopListeningToChannel(c->iId);
		}
	}
}

void MainWindow::on_gsTransmitModePushToTalk_triggered(bool down, QVariant) {
	if (down) {
		setTransmissionMode(Settings::PushToTalk);
	}
}

void MainWindow::on_gsTransmitModeContinuous_triggered(bool down, QVariant) {
	if (down) {
		setTransmissionMode(Settings::Continuous);
	}
}

void MainWindow::on_gsTransmitModeVAD_triggered(bool down, QVariant) {
	if (down) {
		setTransmissionMode(Settings::VAD);
	}
}

void MainWindow::on_gsSendTextMessage_triggered(bool down, QVariant scdata) {
	if (!down || !Global::get().sh || !Global::get().sh->isRunning() || Global::get().uiSession == 0) {
		return;
	}

	QString qsText = scdata.toString();
	if (qsText.isEmpty()) {
		return;
	}

	Channel *c = ClientUser::get(Global::get().uiSession)->cChannel;
	Global::get().sh->sendChannelTextMessage(c->iId, qsText, false);
	Global::get().l->log(Log::TextMessage, tr("To %1: %2").arg(Log::formatChannel(c), qsText),
						 tr("Message to channel %1").arg(c->qsName), true, {}, false, 0, c->iId);
}

void MainWindow::on_gsSendClipboardTextMessage_triggered(bool down, QVariant) {
	if (!down || (QApplication::clipboard()->text().isEmpty())) {
		return;
	}

	// call sendChatbarMessage() instead of on_gsSendTextMessage_triggered() to handle
	// formatting of the content in the clipboard, i.e., href.
	sendChatbarMessage(QApplication::clipboard()->text());
}

void MainWindow::on_gsToggleTalkingUI_triggered(bool down, QVariant) {
	if (down) {
		qaTalkingUIToggle->trigger();
	}
}

void MainWindow::on_gsToggleSearch_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	toggleSearchDialogVisibility();
}

void MainWindow::on_gsServerConnect_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openServerConnectDialog();
}

void MainWindow::on_gsServerDisconnect_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	disconnectFromServer();
}

void MainWindow::on_gsServerInformation_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openServerInformationDialog();
}

void MainWindow::on_gsServerTokens_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openServerTokensDialog();
}

void MainWindow::on_gsServerUserList_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openServerUserListDialog();
}

void MainWindow::on_gsServerBanList_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openServerBanListDialog();
}

void MainWindow::on_gsSelfPrioritySpeaker_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	toggleSelfPrioritySpeaker();
}

void MainWindow::on_gsRecording_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	recording();
}

void MainWindow::on_gsSelfComment_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openSelfCommentDialog();
}

void MainWindow::on_gsServerTexture_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	changeServerTexture();
}

void MainWindow::on_gsServerTextureRemove_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	removeServerTexture();
}

void MainWindow::on_gsSelfRegister_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	selfRegister();
}

void MainWindow::on_gsAudioStats_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openAudioStatsDialog();
}

void MainWindow::on_gsConfigDialog_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openConfigDialog();
}

void MainWindow::on_gsAudioWizard_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openAudioWizardDialog();
}

void MainWindow::on_gsConfigCert_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openCertWizardDialog();
}

void MainWindow::on_gsAudioTTS_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	enableAudioTTS(!Global::get().s.bTTS);
}

void MainWindow::on_gsHelpAbout_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openAboutDialog();
}

void MainWindow::on_gsHelpAboutQt_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	openAboutQtDialog();
}

void MainWindow::on_gsHelpVersionCheck_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	versionCheck();
}

void MainWindow::on_gsTogglePositionalAudio_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	enablePositionalAudio(!Global::get().s.bPositionalAudio);
}

void MainWindow::on_gsMoveBack_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	on_qaMoveBack_triggered();
}

void MainWindow::on_gsCycleListenerAttenuationMode_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	Global::get().s.alwaysAttenuateListeners = !Global::get().s.alwaysAttenuateListeners;
}

void MainWindow::on_gsListenerAttenuationUp_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	Global::get().s.listenerAttenuationFactor = std::min(Global::get().s.listenerAttenuationFactor + 0.1f, 1.0f);
}

void MainWindow::on_gsListenerAttenuationDown_triggered(bool down, QVariant) {
	if (!down) {
		return;
	}

	Global::get().s.listenerAttenuationFactor = std::max(Global::get().s.listenerAttenuationFactor - 0.1f, 0.0f);
}

void MainWindow::on_gsAdaptivePush_triggered(bool down, QVariant variant) {
	if (Global::get().s.atTransmit == Settings::PushToTalk) {
		on_PushToTalk_triggered(down, std::move(variant));
	} else {
		on_PushToMute_triggered(down, std::move(variant));
	}
}

void MainWindow::whisperReleased(QVariant scdata) {
	if (Global::get().iPushToTalk <= 0)
		return;

	ShortcutTarget st = scdata.value< ShortcutTarget >();

	Global::get().iPushToTalk--;

	removeTarget(&st);
	updateTarget();
}

void MainWindow::onResetAudio() {
	qWarning("MainWindow: Start audio reset");
	Audio::stop();
	Audio::start();
	qWarning("MainWindow: Audio reset complete");
}

void MainWindow::viewCertificate(bool) {
	ViewCert vc(Global::get().sh->qscCert, this);
	vc.exec();
}

/**
 * This function prepares the UI for receiving server data. It gets called once the
 * connection to the server is established but before the server Sync is complete.
 */
void MainWindow::serverConnected() {
	closeServerBrowser();
	m_reconnectSoundBlocker.reset();

	Global::get().uiSession    = 0;
	Global::get().pPermissions = ChanACL::None;

#ifdef Q_OS_MACOS
	// Suppress AppNap while we're connected to a server.
	MUSuppressAppNap(true);
#endif

	Global::get().l->clearIgnore();
	Global::get().l->setIgnore(Log::UserJoin);
	Global::get().l->setIgnore(Log::OtherSelfMute);
	QString host, uname, pw;
	unsigned short port;
	Global::get().sh->getConnectionInfo(host, port, uname, pw);
	m_serverDescription.clear();
	Global::get().l->log(Log::ServerConnected, tr("Connected."));
	qaServerDisconnect->setEnabled(true);
	qaServerInformation->setEnabled(true);
	updateFavoriteButton();
	qaServerBanList->setEnabled(true);

	Channel *root = Channel::get(ROOT_CHANNEL_ID);
	pmModel->renameChannel(root, tr("Root"));
	pmModel->setCommentHash(root, QByteArray());
	root->uiPermissions = 0;

	qtvUsers->setRowHidden(0, QModelIndex(), false);

	Global::get().bAllowHTML      = true;
	Global::get().uiMessageLength = 5000;
	Global::get().uiImageLength   = 131072;
	Global::get().uiMaxUsers      = 0;

	enableRecording(true);

	if (Global::get().s.bMute || Global::get().s.bDeaf) {
		Global::get().sh->setSelfMuteDeafState(Global::get().s.bMute, Global::get().s.bDeaf);
	}

	// Update QActions and menus
	on_qmServer_aboutToShow();
	on_qmSelf_aboutToShow();
	qmChannel_aboutToShow();
	qmUser_aboutToShow();
	on_qmConfig_aboutToShow();

#ifdef Q_OS_WIN
	TaskList::addToRecentList(Global::get().s.qsLastServer, uname, host, port);
#endif

	qdwMinimalViewNote->hide();
}

void MainWindow::serverDisconnected(QAbstractSocket::SocketError err, QString reason) {
	// clear ChannelListener
	Global::get().channelListenerManager->clear();

	// Reset move-back history
	qaMoveBack->setEnabled(false);
	m_previousChannels = {};
	m_movedBackFromChannel.reset();

	Global::get().uiSession        = 0;
	Global::get().pPermissions     = ChanACL::None;
	Global::get().bAttenuateOthers = false;
	qaServerDisconnect->setEnabled(false);
	qaServerAddToFavorites->setEnabled(false);
	qaServerInformation->setEnabled(false);
	qaServerBanList->setEnabled(false);
	qtvUsers->setCurrentIndex(QModelIndex());
	qteChat->setEnabled(false);

#ifdef Q_OS_MACOS
	// Remove App Nap suppression now that we're disconnected.
	MUSuppressAppNap(false);
#endif

	QString uname, pw, host;
	unsigned short port;
	Global::get().sh->getConnectionInfo(host, port, uname, pw);

	if (Global::get().sh->hasSynchronized()) {
		QList< Shortcut > &shortcuts = Global::get().s.qlShortcuts;
		// Only save server-specific shortcuts if the client and server have been synchronized before as only then
		// did the client actually load them from the DB. If we store them without having loaded them, we will
		// effectively clear the server-specific shortcuts for this server.
		Global::get().db->setShortcuts(Global::get().sh->qbaDigest, shortcuts);

		// Clear server-specific shortcuts from the list of known shortcuts
		auto it = std::remove_if(shortcuts.begin(), shortcuts.end(),
								 [](const Shortcut &shortcut) { return shortcut.isServerSpecific(); });
		if (it != shortcuts.end()) {
			// Some shortcuts have to be removed
			shortcuts.erase(it, shortcuts.end());

			GlobalShortcutEngine::engine->bNeedRemap = true;
		}
	}

	if (aclEdit) {
		aclEdit->reject();
		delete aclEdit;
		aclEdit = nullptr;
	}

	if (banEdit) {
		banEdit->reject();
		delete banEdit;
		banEdit = nullptr;
	}

	if (userEdit) {
		userEdit->reject();
		delete userEdit;
		userEdit = nullptr;
	}

	if (tokenEdit) {
		tokenEdit->reject();
		delete tokenEdit;
		tokenEdit = nullptr;
	}

	QSet< QAction * > qs;
	qs += QSet< QAction * >(qlServerActions.begin(), qlServerActions.end());
	qs += QSet< QAction * >(qlChannelActions.begin(), qlChannelActions.end());
	qs += QSet< QAction * >(qlUserActions.begin(), qlUserActions.end());

	for (QAction *a : qs) {
		delete a;
	}

	qlServerActions.clear();
	qlChannelActions.clear();
	qlUserActions.clear();

	pmModel->removeAll();
	qtvUsers->setRowHidden(0, QModelIndex(), true);

	// Update QActions and menus
	on_qmServer_aboutToShow();
	on_qmSelf_aboutToShow();
	qmChannel_aboutToShow();
	qmUser_aboutToShow();
	on_qmConfig_aboutToShow();

	// We can't record without a server anyway, so we disable the functionality here
	enableRecording(false);

	if (!Global::get().sh->qlErrors.isEmpty()) {
		for (const QSslError &e : Global::get().sh->qlErrors) {
			Global::get().l->log(Log::Warning, tr("SSL Verification failed: %1").arg(e.errorString().toHtmlEscaped()));
		}
		if (!Global::get().sh->qscCert.isEmpty()) {
			QSslCertificate c = Global::get().sh->qscCert.at(0);
			QString basereason;
			QString actual_digest = QString::fromLatin1(c.digest(QCryptographicHash::Sha1).toHex());
			QString digests_section =
				tr("<li>Server certificate digest (SHA-1):\t%1</li>").arg(ViewCert::prettifyDigest(actual_digest));
			QString expected_digest = Global::get().db->getDigest(host, port);
			if (!expected_digest.isNull()) {
				basereason =
					tr("<b>WARNING:</b> The server presented a certificate that was different from the stored one.");
				digests_section.append(tr("<li>Expected certificate digest (SHA-1):\t%1</li>")
										   .arg(ViewCert::prettifyDigest(expected_digest)));
			} else {
				basereason = tr("Server presented a certificate which failed verification.");
			}
			QStringList qsl;
			for (const QSslError &e : Global::get().sh->qlErrors) {
				qsl << QString::fromLatin1("<li>%1</li>").arg(e.errorString().toHtmlEscaped());
			}

			QMessageBox qmb(QMessageBox::Warning, QLatin1String("Mumble"),
							tr("<p>%1</p><ul>%2</ul><p>The specific errors with this certificate are:</p><ol>%3</ol>"
							   "<p>Do you wish to accept this certificate anyway?<br />(It will also be stored so you "
							   "won't be asked this again.)</p>")
								.arg(basereason)
								.arg(digests_section)
								.arg(qsl.join(QString())),
							QMessageBox::Yes | QMessageBox::No, this);

			qmb.setDefaultButton(QMessageBox::No);
			qmb.setEscapeButton(QMessageBox::No);

			QPushButton *qp = qmb.addButton(tr("&View Certificate"), QMessageBox::ActionRole);
			while (true) {
				int res = qmb.exec();

				if (qmb.clickedButton() == qp) {
					ViewCert vc(Global::get().sh->qscCert, this);
					vc.exec();
					continue;
				} else if (res == QMessageBox::Yes) {
					Global::get().db->setDigest(host, port,
												QString::fromLatin1(c.digest(QCryptographicHash::Sha1).toHex()));
					qaServerDisconnect->setEnabled(true);
					on_Reconnect_timeout();
				}
				break;
			}
		}
	} else if (err == QAbstractSocket::SslHandshakeFailedError) {
		QMessageBox msgBox;
		msgBox.addButton(QMessageBox::Ok);
		msgBox.setIcon(QMessageBox::Warning);
		msgBox.setTextFormat(Qt::RichText);
		msgBox.setWindowTitle(tr("SSL error"));
		msgBox.setText(tr("Mumble is unable to establish a secure connection to the server. (\"%1\")").arg(reason));
		// clang-format off
		msgBox.setInformativeText(
			tr("This could be caused by one of the following scenarios:"
			   "<ul>"
			       "<li>Your client and the server use different encryption standards. This could be because you are using "
			       "a very old client or the server you are connecting to is very old. In the first case, you should update "
			       "your client and in the second case you should contact the server administrator so that they can update "
				   "their server.</li>"
				   "<li>Either your client or the server is using an old operating system that doesn't provide up-to-date "
				   "encryption methods. In this case you should consider updating your OS or contacting the server admin "
				   "so that they can update theirs.</li>"
				   "<li>The server you are connecting to isn't actually a Mumble server. Please ensure that the used server "
				   "address really belongs to a Mumble server and not e.g. to a game server.</li>"
				   "<li>The port you are connecting to does not belong to a Mumble server but instead is bound to a "
				   "completely unrelated process on the server-side. Please double-check you have used the correct port.</li>"
				"</ul>"));
		// clang-format on

		msgBox.exec();
	} else {
		if (!reason.isEmpty()) {
			Global::get().l->log(Log::ServerDisconnected,
								 tr("Server connection failed: %1.").arg(reason.toHtmlEscaped()));
		} else {
			Global::get().l->log(Log::ServerDisconnected, tr("Disconnected from server."));
		}

		ConnectDetails details;
		Global::get().sh->getConnectionInfo(details.host, details.port, details.username, details.password);

		switch (rtLast) {
			case MumbleProto::Reject_RejectType_InvalidUsername:
				(new FailedConnectionDialog(std::move(details), ConnectionFailType::InvalidUsername, this))->show();
				break;
			case MumbleProto::Reject_RejectType_UsernameInUse:
				(new FailedConnectionDialog(std::move(details), ConnectionFailType::UsernameAlreadyInUse, this))
					->show();
				break;
			case MumbleProto::Reject_RejectType_WrongUserPW:
				(new FailedConnectionDialog(std::move(details), ConnectionFailType::AuthenticationFailure, this))
					->show();
				break;
			case MumbleProto::Reject_RejectType_WrongServerPW:
				(new FailedConnectionDialog(std::move(details), ConnectionFailType::InvalidServerPassword, this))
					->show();
				break;
			default:
				if (Global::get().s.bReconnect && !reason.isEmpty()) {
					qaServerDisconnect->setEnabled(true);
					if (bRetryServer) {
						qtReconnect->start();
					}
				}
				break;
		}
	}
	AudioInput::setMaxBandwidth(-1);

	if (Global::get().s.bMinimalView) {
		qdwMinimalViewNote->show();
	}

	emit disconnectedFromServer();
}

void MainWindow::resolverError(QAbstractSocket::SocketError, QString reason) {
	if (!reason.isEmpty()) {
		Global::get().l->log(Log::ServerDisconnected, tr("Server connection failed: %1.").arg(reason.toHtmlEscaped()));
	} else {
		Global::get().l->log(Log::ServerDisconnected, tr("Server connection failed."));
	}

	if (Global::get().s.bReconnect) {
		qaServerDisconnect->setEnabled(true);
		if (bRetryServer) {
			qtReconnect->start();
		}
	}
}

void MainWindow::showRaiseWindow() {
	setWindowState(windowState() & ~Qt::WindowMinimized);
	QTimer::singleShot(0, [this]() {
		show();
		raise();
		activateWindow();
		setWindowState(windowState() | Qt::WindowActive);
	});
}

void MainWindow::highlightWindow() {
	QApplication::alert(this);
}

void MainWindow::on_qaTalkingUIToggle_triggered() {
	if (!Global::get().talkingUI) {
		qCritical("MainWindow: Attempting to show Talking UI before it has been created!");
		return;
	}

	Global::get().talkingUI->setVisible(!Global::get().talkingUI->isVisible());

	Global::get().s.bShowTalkingUI = Global::get().talkingUI->isVisible();
}

/**
 * This function updates the qteChat bar default text according to
 * the selected user/channel in the users treeview.
 */
void MainWindow::qtvUserCurrentChanged(const QModelIndex &, const QModelIndex &) {
	updateChatBar();
}

void MainWindow::updateChatBar() {
	User *p    = pmModel->getUser(qtvUsers->currentIndex());
	Channel *c = pmModel->getChannel(qtvUsers->currentIndex());

	if (Global::get().uiSession == 0) {
		qteChat->setDefaultText(tr("<center>Not connected</center>"), true);
	} else if (!Global::get().s.bChatBarUseSelection || !p || p->uiSession == Global::get().uiSession) {
		// Channel tree target
		if (!Global::get().s.bChatBarUseSelection || !c) // If no channel selected fallback to current one
			c = ClientUser::get(Global::get().uiSession)->cChannel;

		qteChat->setDefaultText(
			tr("<center>Type message to channel '%1' here</center>").arg(c->qsName.toHtmlEscaped()));
	} else {
		// User target
		qteChat->setDefaultText(tr("<center>Type message to user '%1' here</center>").arg(p->qsName.toHtmlEscaped()));
	}

	updateMenuPermissions();
}

void MainWindow::customEvent(QEvent *evt) {
	if (evt->type() == MB_QEVENT) {
		MessageBoxEvent *mbe = static_cast< MessageBoxEvent * >(evt);
		Global::get().l->log(Log::Information, mbe->msg);
		return;
	} else if (evt->type() == OU_QEVENT) {
		OpenURLEvent *oue = static_cast< OpenURLEvent * >(evt);
		openUrl(oue->url);
		return;
	} else if (evt->type() != SERVERSEND_EVENT) {
		return;
	}

	ServerHandlerMessageEvent *shme = static_cast< ServerHandlerMessageEvent * >(evt);

#define PROCESS_MUMBLE_TCP_MESSAGE(name, value)                                                    \
		case mumble::Protocol::TCPMessageType::name: {                                                 \
			MumbleProto::name msg;                                                                     \
			if (msg.ParseFromArray(shme->qbaMsg.constData(), static_cast< int >(shme->qbaMsg.size()))) \
				msg##name(msg);                                                                        \
			break;                                                                                     \
		}

	switch (shme->type) { MUMBLE_ALL_TCP_MESSAGES }


#undef PROCESS_MUMBLE_TCP_MESSAGE
}


void MainWindow::on_qteLog_anchorClicked(const QUrl &url) {
	if (!handleSpecialContextMenu(url, QCursor::pos(), true)) {
		if (url.scheme() != QLatin1String("file") && url.scheme() != QLatin1String("qrc") && !url.isRelative())
			QDesktopServices::openUrl(url);
	}
}

void MainWindow::on_qteLog_highlighted(const QUrl &url) {
	if (url.scheme() == QString::fromLatin1("clientid") || url.scheme() == QString::fromLatin1("channelid"))
		return;

	if (!url.isValid())
		QToolTip::hideText();
	else {
		if (isActiveWindow()) {
			QToolTip::showText(QCursor::pos(), url.toString(), qteLog, QRect());
		}
	}
}

void MainWindow::context_triggered() {
	QAction *a = qobject_cast< QAction * >(sender());

	Channel *c    = pmModel->getChannel(qtvUsers->currentIndex());
	ClientUser *p = pmModel->getUser(qtvUsers->currentIndex());

	MumbleProto::ContextAction mpca;
	mpca.set_action(u8(a->data().toString()));
	if (p && p->uiSession)
		mpca.set_session(p->uiSession);
	if (c)
		mpca.set_channel_id(c->iId);
	Global::get().sh->sendMessage(mpca);
}

/**
 * Presents a file open dialog, opens the selected picture and returns it.
 * @return Pair consisting of the raw file contents and the image. Uninitialized on error or cancel.
 */
QPair< QByteArray, QImage > MainWindow::openImageFile() {
	QPair< QByteArray, QImage > retval;

	QString fname =
		QFileDialog::getOpenFileName(this, tr("Choose image file"), getImagePath(), tr("Images (*.png *.jpg *.jpeg)"));

	if (fname.isNull())
		return retval;

	QFile f(fname);
	if (!f.open(QIODevice::ReadOnly)) {
		QMessageBox::warning(this, tr("Failed to load image"), tr("Could not open file for reading."));
		return retval;
	}

	updateImagePath(fname);

	QByteArray qba = f.readAll();
	f.close();

	QBuffer qb(&qba);
	qb.open(QIODevice::ReadOnly);

	QImageReader qir;
	qir.setAutoDetectImageFormat(false);

	QByteArray fmt;
	if (!RichTextImage::isValidImage(qba, fmt)) {
		QMessageBox::warning(this, tr("Failed to load image"), tr("Image format not recognized."));
		return retval;
	}

	qir.setFormat(fmt);
	qir.setDevice(&qb);

	QImage img = qir.read();
	if (img.isNull()) {
		QMessageBox::warning(this, tr("Failed to load image"), tr("Image format not recognized."));
		return retval;
	}

	retval.first  = qba;
	retval.second = img;

	return retval;
}

void MainWindow::logChangeNotPermanent(const QString &actionName, ClientUser *const p) const {
	Global::get().l->log(
		Log::Warning,
		QObject::tr(
			"\"%1\" could not be saved permanently and is lost on restart because %2 does not have a certificate.")
			.arg(actionName)
			.arg(Log::formatClientUser(p, Log::Target)));
}

void MainWindow::destroyUserInformation() {
	UserInformation *ui = static_cast< UserInformation * >(sender());
	QMap< unsigned int, UserInformation * >::iterator i;
	for (i = qmUserInformations.begin(); i != qmUserInformations.end(); ++i) {
		if (i.value() == ui) {
			qmUserInformations.erase(i);
			return;
		}
	}
}

void MainWindow::showServerBrowser(bool autoconnect) {
	if (m_browser || !m_layoutReady || !Global::get().s.bSidebarLayout || Global::get().s.bMinimalView
		|| Global::get().bQuit || Global::get().uiSession || qtReconnect->isActive()
		|| (Global::get().sh && Global::get().sh->isRunning())) {
		return;
	}
	m_browser = new ConnectDialog(m_pages, autoconnect, true);
	auto *bar = new ChannelSidebar(nullptr, *qaAudioMute, *qaAudioDeaf, *qaConfigDialog, m_browser);
	m_browser->setProfileBar(bar);
	connect(bar, &ChannelSidebar::editProfileRequested, this, [this,bar]() { showProfileMenu(bar); });
	refreshProfile();
	m_pages->addWidget(m_browser);
	m_pages->setCurrentWidget(m_browser);
	connect(m_browser, &ConnectDialog::serverChosen, this, [this, selected = m_browser]() {
		if (selected != m_browser) {
			return;
		}
		closeServerBrowser();
		connectToSelection(*selected);
	});
	updateCompactLayout();
	m_browser->qtwServers->setFocus();
}

void MainWindow::closeServerBrowser() {
	if (!m_browser) {
		return;
	}
	auto *browser = m_browser;
	m_browser = nullptr;
	m_pages->setCurrentWidget(m_sidebar.get());
	m_pages->removeWidget(browser);
	browser->deleteLater();
	if (m_layoutReady) {
		updateCompactLayout();
	}
}

void MainWindow::connectToSelection(const ConnectDialog &selection) {
	if (selection.qsServer.isEmpty() || !selection.usPort || selection.qsUsername.isEmpty()) {
		return;
	}
	startConnection(selection.qsServer, selection.usPort, selection.qsUsername, selection.qsPassword);
}

void MainWindow::startConnection(QString host, unsigned short port, QString username, QString password) {
	username = username.trimmed();
	if (password.isEmpty() && !Global::get().s.bSuppressIdentity
		&& username.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) != 0)
		password = Global::get().db->serverPassword(host, port);
	qtReconnect->stop();
	recreateServerHandler();
	closeServerBrowser();
	qsDesiredChannel = QString();
	rtLast           = MumbleProto::Reject_RejectType_None;
	bRetryServer     = username.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) != 0;
	qaServerDisconnect->setEnabled(true);
	Global::get().l->log(Log::Information,
						 tr("Connecting to server %1.").arg(Log::msgColor(host.toHtmlEscaped(), Log::Server)));
	Global::get().sh->setConnectionInfo(host, port, username, password);
	Global::get().sh->start(QThread::TimeCriticalPriority);
	updateFavoriteButton();
}

void MainWindow::openServerConnectDialog(bool autoconnect) {
	// Wait for this window to be mapped before opening the dialog, otherwise
	// Wayland compositors may not recognize the parent-child relationship.
	if (!windowHandle() || !windowHandle()->isExposed()) {
		// Ensure windowHandle() is non-null by forcing native window creation
		setAttribute(Qt::WA_NativeWindow);
		windowHandle()->installEventFilter(
			new ExposeEventFilter(this, [this, autoconnect]() { openServerConnectDialog(autoconnect); }));
		return;
	}

	showServerBrowser(autoconnect);
	if (m_browser) {
		m_browser->qtwServers->setFocus();
		return;
	}

	// Keep the current channel available when choosing another server mid-call.
	ConnectDialog chooser(this, autoconnect, true);
	if (chooser.execPanel(this) == QDialog::Accepted) {
		connectToSelection(chooser);
	}
	updateFavoriteButton();
}

void MainWindow::disconnectFromServer() {
	if (qtReconnect->isActive()) {
		qtReconnect->stop();
		qaServerDisconnect->setEnabled(false);
		showServerBrowser();
	}

	m_reconnectSoundBlocker.reset();

	if (Global::get().sh && Global::get().sh->isRunning()) {
		Global::get().sh->disconnect();
	}
}

void MainWindow::addServerAsFavorite() {
	if (Global::get().uiSession == 0) {
		return;
	}
	QString host, username, password;
	unsigned short port;
	Global::get().sh->getConnectionInfo(host, port, username, password);
	ServerItem currentServer = ServerItem(host, host, port, {}, {});
	Global::get().db->addFavorite(currentServer.toFavoriteServer());
	qaServerAddToFavorites->setEnabled(false);
	Global::get().l->log(Log::Information,
						 tr("Added %1 to favorites.").arg(Log::msgColor(host.toHtmlEscaped(), Log::Server)));
}

void MainWindow::openServerInformationDialog() {
	if (!Global::get().sh || !Global::get().uiSession) {
		return;
	}
	auto *infoDialog = new ServerInformation(this, m_serverDescription);
	infoDialog->setAttribute(Qt::WA_DeleteOnClose);
	connect(this, &MainWindow::disconnectedFromServer, infoDialog, &QDialog::reject);
	infoDialog->show();
}

void MainWindow::openServerTokensDialog() {
	if (tokenEdit) {
		tokenEdit->reject();
		delete tokenEdit;
		tokenEdit = nullptr;
	}

	tokenEdit = new Tokens(this);
	tokenEdit->show();
}

void MainWindow::openServerUserListDialog() {
	Global::get().sh->requestUserList();

	if (userEdit) {
		userEdit->reject();
		delete userEdit;
		userEdit = nullptr;
	}
}

void MainWindow::openServerBanListDialog() {
	Global::get().sh->requestBanList();

	if (banEdit) {
		banEdit->reject();
		delete banEdit;
		banEdit = nullptr;
	}
}

void MainWindow::toggleSelfPrioritySpeaker() {
	ClientUser *p = ClientUser::get(Global::get().uiSession);
	if (!p)
		return;

	MumbleProto::UserState mpus;
	mpus.set_session(p->uiSession);
	mpus.set_priority_speaker(!p->bPrioritySpeaker);
	Global::get().sh->sendMessage(mpus);
}

void MainWindow::recording() {
	if (voiceRecorderDialog) {
		voiceRecorderDialog->show();
		voiceRecorderDialog->raise();
		voiceRecorderDialog->activateWindow();
	} else {
		voiceRecorderDialog = new VoiceRecorderDialog(this);
		connect(voiceRecorderDialog, SIGNAL(finished(int)), this, SLOT(voiceRecorderDialog_finished(int)));
		QObject::connect(Global::get().sh.get(), &ServerHandler::disconnected, voiceRecorderDialog, &QDialog::reject);
		voiceRecorderDialog->show();
	}
}

void MainWindow::openSelfCommentDialog() {
	editProfile();
}

static QIcon localAvatar(const LocalProfile &profile) {
	if (profile.avatar.isEmpty()) return Avatar::displayIcon({});
	return Avatar::displayIcon(Avatar(profile.avatar).frame(false));
}

void MainWindow::refreshProfile() {
	const auto profile = LocalProfiles::get().current();
	if (m_browser) {
		auto *bar = m_browser->findChild< ChannelSidebar * >();
		if (bar) {
			bar->setAvatar(localAvatar(profile));
			bar->setUser(profile.name.isEmpty() ? tr("Set up profile") : profile.name, tr("Offline"));
		}
	}
	updateSidebar();
	updateSidebarAvatar();
}

void MainWindow::showProfileMenu(ChannelSidebar *bar) {
	auto profiles = LocalProfiles::get();
	if (!profiles.valid) {
		QMessageBox::warning(this, tr("Profiles"),
							 tr("Your profile file could not be read. Restore it before making changes."));
		return;
	}
	QMenu menu(this);
	menu.setObjectName(QStringLiteral("profileSwitcher"));
	menu.setMinimumWidth(qMin(300, bar->width()));
	auto *current =
		menu.addAction(localAvatar(profiles.current()), QString(profiles.current().name).replace("&", "&&"));
	current->setText(current->text() + QLatin1Char('\t') + tr("Edit profile…"));
	if (profiles.entries.size() > 1)
		menu.addSeparator();
	auto activeFont = menu.font();
	activeFont.setBold(true);
	current->setFont(activeFont);
	for (int i = 0; i < profiles.entries.size(); ++i) {
		if (i == profiles.active)
			continue;
		const auto &other = profiles.entries.at(i);
		auto *action      = menu.addAction(localAvatar(other), QString(other.name).replace("&", "&&"));
		action->setData(i);
	}
	menu.addSeparator();
	auto *create  = menu.addAction(outlineIcon("M13 8a4 4 0 1 1-8 0 4 4 0 1 1 8 0M2 20a7 6 0 0 1 14 0M19 8v6m-3-3h6",
											   palette().highlight().color()),
								   tr("Create profile…"));
	auto *restore = menu.addAction(outlineIcon("M12 15V3m-5 5 5-5 5 5M4 15v3a3 3 0 0 0 3 3h10a3 3 0 0 0 3-3v-3", palette().highlight().color()),
								   tr("Import profile…"));
	auto rect     = bar->profileRect();
	QPoint pos    = bar->profileAtTop()
						? rect.bottomLeft()
						: rect.topLeft() - QPoint(0, menu.sizeHint().height() + ChannelSidebar::ProfileClearance);
	auto *choice  = menu.exec(pos);
	if (!choice)
		return;
	if (choice == restore) {
		importProfile();
	} else if (choice == current || choice == create) {
		editProfile(choice == create);
	} else if (choice->data().isValid()) {
		profiles.active = choice->data().toInt();
		applyProfiles(profiles, true, false);
	}
}

void MainWindow::applyProfiles(const LocalProfiles &profiles, bool switching, bool removing) {
	const bool online = Global::get().uiSession && Global::get().sh;
	QString host, previous, password;
	unsigned short port = 0;
	if (online)
		Global::get().sh->getConnectionInfo(host, port, previous, password);
	if (switching && online && !removing) {
		if (QMessageBox::question(
				this, tr("Switch profile"),
				tr("Leave this call and reconnect as %1?").arg(profiles.current().name.toHtmlEscaped()),
				QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
			!= QMessageBox::Yes)
			return;
	}
	if (switching) {
		qtReconnect->stop();
		bRetryServer = false;
	}
	if (switching && Global::get().sh && Global::get().sh->isRunning()) {
		// Wait for the old connection to release its identity before changing it.
		auto *handler = Global::get().sh.get();
		connect(
			handler, &QThread::finished, this,
			[this, handler, profiles, removing, host, port]() {
				if (Global::get().sh.get() != handler || Global::get().bQuit)
					return;
				if (!saveProfiles(profiles))
					return;
				if (!removing && !host.isEmpty())
					startConnection(host, port, profiles.current().name, {});
			},
			static_cast< Qt::ConnectionType >(Qt::QueuedConnection | Qt::SingleShotConnection));
		disconnectFromServer();
		return;
	}
	if (!saveProfiles(profiles))
		return;
	if (!switching && online)
		publishProfile();
}

bool MainWindow::saveProfiles(const LocalProfiles &profiles) {
	if (!profiles.save()) {
		QMessageBox::warning(
			this, tr("Profiles"),
			tr("Could not save profiles. Check file permissions and whether another client changed the file."));
		return false;
	}
	Global::get().s.qsUsername = profiles.current().name;
	refreshProfile();
	return true;
}

void MainWindow::publishProfile() {
	const auto server = Global::get().sh;
	auto *user        = ClientUser::get(Global::get().uiSession);
	if (!server || !user || user->iId == 0 || !server->hasSynchronized() || Global::get().s.bSuppressIdentity)
		return;
	const auto profiles = LocalProfiles::get();
	if (!profiles.configured || user->qsName.compare(QLatin1String("SuperUser"), Qt::CaseInsensitive) == 0)
		return;
	const auto &p = profiles.current();
	if (server->profileBanners && user->property("profileBanner").toByteArray() != p.banner) {
		MumbleProto::UserState state;
		state.set_profile_banner(p.banner.toStdString());
		server->sendMessage(state);
	}
	const QString bio =
		Global::get().bAllowHTML ? p.bio.toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br/>")) : p.bio;
	if (bio.isEmpty() ? !user->qbaCommentHash.isEmpty() || !user->qsComment.isEmpty()
					  : user->qsComment != bio && user->qbaCommentHash != sha1(bio)) {
		if (!Global::get().uiMessageLength || bio.toUtf8().size() <= Global::get().uiMessageLength) {
			server->setUserComment(user->uiSession, bio);
		} else {
			Global::get().l->log(Log::Warning, tr("Your bio exceeds this server's message limit."));
		}
	}
	if (p.avatar.isEmpty() ? !user->qbaTextureHash.isEmpty() : user->qbaTextureHash != sha1(p.avatar)) {
		if (!Global::get().uiImageLength || p.avatar.size() <= Global::get().uiImageLength) {
			server->setUserTexture(user->uiSession, p.avatar);
		} else {
			Global::get().l->log(Log::Warning, tr("Your avatar exceeds this server's image limit."));
		}
	}
}

bool MainWindow::readProfileBackup(QWidget *parent, LocalProfile &imported) {
	const QString path = QFileDialog::getOpenFileName(parent, tr("Import profile"), {},
		tr("Mumble profile or certificate (*.p12 *.pfx)"));
	if (path.isEmpty()) return false;
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly) || file.size() > ProfileArchive::MaxBytes) {
		QMessageBox::warning(parent, tr("Import profile"), tr("Choose a readable PKCS#12 file up to 2 MiB."));
		return false;
	}
	const auto bytes = file.read(ProfileArchive::MaxBytes + 1);
	auto result = ProfileArchive::decode(bytes, {}, imported);
	while (result == ProfileArchive::Result::Locked) {
		bool ok = false;
		const auto password = QInputDialog::getText(parent, tr("Import profile"),
			tr("Enter the backup password"), QLineEdit::Password, {}, &ok);
		if (!ok) return false;
		result = ProfileArchive::decode(bytes, password, imported);
		if (result == ProfileArchive::Result::Locked
			&& QMessageBox::warning(parent, tr("Import profile"), tr("Incorrect password or unsupported certificate."),
				QMessageBox::Retry | QMessageBox::Cancel) != QMessageBox::Retry) return false;
	}
	if (result == ProfileArchive::Result::Invalid) {
		QMessageBox::warning(parent, tr("Import profile"), tr("Invalid or unsupported profile backup."));
		return false;
	}
	return true;
}

void MainWindow::importProfile() {
	LocalProfile imported;
	if (readProfileBackup(this, imported))
		editProfile(true, &imported);
}

void MainWindow::editProfile(bool create, const LocalProfile *imported, bool firstRun) {
	auto profiles = LocalProfiles::get();
	if (!profiles.valid)
		return;
	LocalProfile draft = create ? LocalProfile{} : profiles.current();
	int target = profiles.active;
	if (imported) {
		draft = *imported;
		for (int i = 0; i < profiles.entries.size(); ++i) {
			const auto &existing = profiles.entries.at(i);
			if (existing.certificate.first.isEmpty() || existing.certificate.first.first() != draft.certificate.first.first())
				continue;
			create = false;
			target = i;
			if (draft.name.isEmpty()) draft = existing;
			draft.id = existing.id;
			draft.certificate = existing.certificate;
			break;
		}
	}
	ProfileDialog dialog(this, draft.name, draft.name.isEmpty() ? tr("Your profile") : draft.name, localAvatar(draft),
						 true, false, 5000, firstRun);
	if (imported) {
		dialog.setWindowTitle(tr("Import profile"));
		dialog.setImportMode(create ? QString() : profiles.entries.at(target).name, !create);
	} else if (create) {
		dialog.setWindowTitle(tr("Create profile"));
	}
	dialog.setDescription(draft.bio, false);
	dialog.setBanner(draft.banner);
	if (!firstRun && !draft.certificate.first.isEmpty()) {
		const auto &cert = draft.certificate.first.first();
		// Match Murmur's user hash, including lowercase hexadecimal encoding.
		dialog.setCertificateInfo(QString::fromLatin1(cert.digest(QCryptographicHash::Sha1).toHex()),
								  cert.expiryDate().toLocalTime().date());
	}
	auto *removeAvatar = dialog.removeAvatar;
	removeAvatar->setEnabled(!draft.avatar.isEmpty());
	if (firstRun) {
		connect(dialog.importBackup, &QPushButton::clicked, &dialog, [&]() {
			LocalProfile backup;
			if (!readProfileBackup(&dialog, backup))
				return;
			draft = backup;
			draft.id.clear();
			dialog.setUsername(draft.name);
			dialog.setAvatar(localAvatar(draft));
			dialog.setDescription(draft.bio, false);
			dialog.setBanner(draft.banner);
			removeAvatar->setEnabled(!draft.avatar.isEmpty());
			dialog.setImportMode({}, false);
		});
	}
	connect(removeAvatar, &QAction::triggered, &dialog, [&]() {
		draft.avatar.clear();
		dialog.setAvatar(localAvatar(draft));
		removeAvatar->setEnabled(false);
	});
	auto applyAvatar = [&](const QByteArray &picture) {
		if (picture.isEmpty())
			return;
		draft.avatar = picture;
		dialog.setAvatar(localAvatar(draft));
		removeAvatar->setEnabled(true);
	};
	connect(dialog.pasteAvatar, &QAction::triggered, &dialog, [&]() {
		const auto picture = QApplication::clipboard()->image();
		QBuffer png;
		png.open(QIODevice::WriteOnly);
		if (picture.width() > 4096 || picture.height() > 4096 || !picture.save(&png, "PNG")) {
			QMessageBox::warning(&dialog, tr("Avatar"), tr("Paste an image up to 4096 × 4096."));
			return;
		}
		applyAvatar(Avatar::editImage(&dialog, png.data(), 131072));
	});
	connect(dialog.changeAvatar, &QAction::triggered, &dialog, [&]() {
		const auto path =
			QFileDialog::getOpenFileName(&dialog, tr("Choose avatar"), getImagePath(), tr("Avatars (*.png *.gif)"));
		if (path.isEmpty())
			return;
		updateImagePath(path);
		applyAvatar(Avatar::edit(&dialog, path, 131072));
	});
	if (!create && !imported && profiles.entries.size() > 1) {
		auto *remove = dialog.deleteProfile;
		remove->show();
		connect(remove, &QPushButton::clicked, &dialog, [&]() {
			if (QMessageBox::warning(&dialog, tr("Delete profile"),
									 tr("Delete %1 from this device? You will disconnect. Export your profile "
										"first to keep access to registered accounts. Server copies are unchanged.")
										 .arg(draft.name.toHtmlEscaped()),
									 QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel)
				== QMessageBox::Yes)
				dialog.done(ProfileDialog::Deleted);
		});
	}
	if (!firstRun && !create && !imported) {
		dialog.exportProfile->show();
		const bool validCertificate = CertWizard::validateCert(draft.certificate);
		dialog.exportProfile->setProperty("hasCertificate",validCertificate);
		dialog.exportProfile->setEnabled(!draft.name.isEmpty() && validCertificate);
		connect(dialog.exportProfile, &QPushButton::clicked, &dialog, [&]() {
			auto backup   = draft;
			backup.banner = dialog.banner;
			backup.name   = dialog.username();
			backup.bio    = dialog.comment();
			CertWizard::exportProfile(&dialog, backup);
		});
	}
	const int result = firstRun || !isVisible() ? dialog.exec() : dialog.execPanel(this);
	if (result == ProfileDialog::Deleted && !create && profiles.entries.size() > 1) {
		profiles.entries.removeAt(profiles.active);
		profiles.active = 0;
		applyProfiles(profiles, true, true);
		return;
	}
	if (result != QDialog::Accepted)
		return;
	draft.name = dialog.username();
	draft.bio  = dialog.comment();
	draft.banner = dialog.banner;
	if (firstRun) {
		if (!CertWizard::validateCert(draft.certificate))
			draft.certificate = CertWizard::generateNewCert();
		if (!CertWizard::validateCert(draft.certificate)) {
			QMessageBox::warning(this, tr("Profiles"), tr("Could not create a profile certificate."));
			return;
		}
		// The first profile owns the settings certificate. Never add a second, unnamed identity.
		profiles.entries[target] = draft;
		if (saveProfiles(profiles)) {
			Global::get().s.kpCertificate = draft.certificate;
			Global::get().s.save();
		}
		return;
	}
	if (create) {
		draft.id          = QUuid::createUuid().toString(QUuid::WithoutBraces);
		if (!imported) draft.certificate = CertWizard::generateNewCert();
		if (!CertWizard::validateCert(draft.certificate)) {
			QMessageBox::warning(this, tr("Profiles"), tr("Could not create a profile certificate."));
			return;
		}
		if (!profiles.configured && profiles.current().name.isEmpty()) {
			// Keep the original certificate accessible until its owner names it.
			profiles.entries[0].name = tr("Original profile");
		}
		target = static_cast< int >(profiles.entries.size());
		profiles.entries.append(draft);
	} else {
		profiles.entries[target] = draft;
	}
	const bool switching = target != profiles.active;
	profiles.active = target;
	applyProfiles(profiles, switching, false);
}

void MainWindow::changeServerTexture() {
	editProfile();
}

void MainWindow::removeServerTexture() {
	editProfile();
}

void MainWindow::selfRegister() {
	ClientUser *p = ClientUser::get(Global::get().uiSession);
	if (!p)
		return;

	QMessageBox::StandardButton result;
	result =
		QMessageBox::question(this, tr("Register yourself as %1").arg(p->qsName),
							  tr("<p>You are about to register yourself on this server. This action cannot be undone, "
								 "and your username cannot be changed once this is done. You will forever be known as "
								 "'%1' on this server.</p><p>Are you sure you want to register yourself?</p>")
								  .arg(p->qsName.toHtmlEscaped()),
							  QMessageBox::Yes | QMessageBox::No);

	if (result == QMessageBox::Yes)
		Global::get().sh->registerUser(p->uiSession);
}

void MainWindow::openAudioStatsDialog() {
	AudioStats *as = new AudioStats(this);
	as->show();
}

void MainWindow::openConfigDialog() {
	if (Global::get().inConfigUI)
		return;
	Global::get().inConfigUI = true;
	WidgetMotion::Shade shade(this);
	shade.setObjectName(QStringLiteral("settingsShade"));
	ConfigDialog *dlg = new ConfigDialog(&shade);
	connect(dlg, &ConfigDialog::editProfileRequested, this, [this]() { editProfile(); });
#ifdef USE_VIDEO_CODEC
	if (m_videoPreview && m_serverVideo)
		dlg->sharingActions = { m_videoPreview->cameraAction(), m_videoPreview->screenAction() };
#endif

	QObject::connect(dlg, &ConfigDialog::settingsAccepted, Global::get().talkingUI, &TalkingUI::on_settingsChanged);
	QObject::connect(dlg, &ConfigDialog::settingsAccepted, []() {
		if (Global::get().s.requireThemeApplication) {
			Themes::apply();
		}
	});

	if (dlg->execPanel() == QDialog::Accepted) {
		// Recreate the browser with the new proxy and discovery preferences.
		if (m_browser) {
			delete m_browser;
			m_browser = nullptr;
		}
		setupView(false);
		showServerBrowser();
		showRaiseWindow();
		updateTransmitModeComboBox(Global::get().s.atTransmit);
		updateUserModel();
		emit talkingStatusChanged();

		if (Global::get().s.requireRestartToApply) {
			if (Global::get().s.requireRestartToApply
				&& QMessageBox::question(
					   this, tr("Restart Mumble?"),
					   tr("Some settings will only apply after a restart of Mumble. Restart Mumble now?"),
					   QMessageBox::Yes | QMessageBox::No)
					   == QMessageBox::Yes) {
				forceQuit     = true;
				restartOnQuit = true;

				close();
			}
		}
	}

	Global::get().inConfigUI = false;

	delete dlg;
}

void MainWindow::openAudioWizardDialog() {
	AudioWizard *aw = new AudioWizard(this);
	aw->exec();
	delete aw;
}

void MainWindow::openCertWizardDialog() {
	CertWizard *cw = new CertWizard(this);
	cw->exec();
	delete cw;
}

void MainWindow::enableAudioTTS(bool enable) {
	Global::get().s.bTTS = enable;
}

void MainWindow::openAboutDialog() {
	AboutDialog adAbout(this);
	adAbout.exec();
}

void MainWindow::openAboutQtDialog() {
	QMessageBox::aboutQt(this, tr("About Qt"));
}

void MainWindow::versionCheck() {
	new VersionCheck(false, this);
}

void MainWindow::enablePositionalAudio(bool enable) {
	Global::get().s.bPositionalAudio = enable;
}

void MainWindow::on_muteCuePopup_triggered() {
	if (Global::get().s.muteCueShown || Global::get().inConfigUI) {
		return;
	}

	Global::get().s.muteCueShown = true;
	QMessageBox mb(
		QMessageBox::Warning, QLatin1String("Mumble"),
		tr("That sound was the mute cue. It activates when you speak while muted. Would you like to keep it enabled?"),
		QMessageBox::NoButton, this);
	QPushButton *accept = mb.addButton(tr("Yes"), QMessageBox::YesRole);
	QPushButton *reject = mb.addButton(tr("No"), QMessageBox::NoRole);
	mb.setDefaultButton(accept);
	mb.setEscapeButton(accept);
	mb.exec();

	if (mb.clickedButton() == reject) {
		Global::get().s.bTxMuteCue = false;
	}
}

void MainWindow::showImageDialog() {
	if (!qtcSaveImageCursor.isNull() && qtcSaveImageCursor.charFormat().isImageFormat()) {
		QTextImageFormat imgFmt = qtcSaveImageCursor.charFormat().toImageFormat();
		QString resName         = imgFmt.name();
		QImage img = ChatImages::image(*qteLog->document(), resName);

		if (!img.isNull()) {
			QPixmap pixmap             = QPixmap::fromImage(img);
			ResponsiveImageDialog *dlg = new ResponsiveImageDialog(pixmap, this);
			dlg->exec();
			delete dlg;
		} else {
			QMessageBox::warning(this, tr("Error"), tr("Failed to decode image."));
		}
	}
}
