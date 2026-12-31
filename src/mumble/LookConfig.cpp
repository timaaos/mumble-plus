// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#include "LookConfig.h"
#include "Themes.h"

#include "AudioInput.h"
#include "AudioOutput.h"
#include "MainWindow.h"
#include "SearchDialog.h"
#include "Global.h"

#include <QTabBar>
#include <QColorDialog>
#include <QDesktopServices>
#include <QSystemTrayIcon>
#include <QtCore/QFileSystemWatcher>
#include <QtCore/QStack>
#include <QtCore/QTimer>

#include <optional>

const QString LookConfig::name = QLatin1String("LookConfig");

static ConfigWidget *LookConfigNew(Settings &st) {
	return new LookConfig(st);
}

static ConfigRegistrar registrar(1100, LookConfigNew);

LookConfig::LookConfig(Settings &st) : ConfigWidget(st) {
	setupUi(this);
	connect(qcbSidebarLayout, &QCheckBox::toggled, this, [this](bool enabled) {
		qcbLockLayout->setVisible(!enabled && s.wlWindowLayout == Settings::LayoutCustom);
		qcbShowTransmitModeComboBox->setVisible(!enabled);
	});

	if (!QSystemTrayIcon::isSystemTrayAvailable()) {
		qgbTray->hide();
	}

#ifdef Q_OS_MACOS
	// Qt can not hide the window via the native macOS hide function. This should be re-evaluated with new Qt versions.
	qcbHideTray->hide();
#endif

	// Measuring every translated language name triggers font fallback for every script.
	qcbLanguage->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
	qcbLanguage->setMinimumContentsLength(15);
	qcbLanguage->addItem(tr("System default"));

	qcbExpand->addItem(tr("None"), Settings::NoChannels);
	qcbExpand->addItem(tr("Only with users"), Settings::ChannelsWithUsers);
	qcbExpand->addItem(tr("All"), Settings::AllChannels);

	qcbChannelDrag->insertItem(Settings::Ask, tr("Ask"), Settings::Ask);
	qcbChannelDrag->insertItem(Settings::DoNothing, tr("Do Nothing"), Settings::DoNothing);
	qcbChannelDrag->insertItem(Settings::Move, tr("Move"), Settings::Move);

	qcbUserDrag->insertItem(Settings::Ask, tr("Ask"), Settings::Ask);
	qcbUserDrag->insertItem(Settings::DoNothing, tr("Do Nothing"), Settings::DoNothing);
	qcbUserDrag->insertItem(Settings::Move, tr("Move"), Settings::Move);

	connect(qbClearBackgroundColor, &QPushButton::clicked, this, &LookConfig::talkinguiBackgroundCleared);
	connect(qbBackgroundColor, &QPushButton::clicked, this, &LookConfig::qbBackgroundColor_clicked);

	connect(followSystem, &QCheckBox::toggled, themePages->tabBar(), &QTabBar::setVisible);
	lightGallery->setAccessibleName(tr("Light themes"));
	darkGallery->setAccessibleName(tr("Dark themes"));
	connect(themeSearch, &QLineEdit::textChanged, this, &LookConfig::filterThemes);

	QDir userThemeDirectory = Themes::getUserThemesDirectory();
	if (userThemeDirectory.exists()) {
		m_themeDirectoryWatcher = new QFileSystemWatcher(this);

		// Use a timer to cut down floods of directory changes. We only want
		// to trigger a refresh after nothing has happened for 200ms in the
		// watched directory.
		m_themeDirectoryDebouncer = new QTimer(this);
		m_themeDirectoryDebouncer->setSingleShot(true);
		m_themeDirectoryDebouncer->setInterval(200);
		m_themeDirectoryDebouncer->connect(m_themeDirectoryWatcher, SIGNAL(directoryChanged(QString)), SLOT(start()));

		connect(m_themeDirectoryDebouncer, SIGNAL(timeout()), SLOT(themeDirectoryChanged()));
		m_themeDirectoryWatcher->addPath(userThemeDirectory.path());

		QUrl userThemeDirectoryUrl = QUrl::fromLocalFile(userThemeDirectory.path());
		// This button is located below the theme selector in the ui config and opens the user theme directory
		connect(qpbThemesDirectory, &QPushButton::clicked, this,
				[userThemeDirectoryUrl]() { QDesktopServices::openUrl(userThemeDirectoryUrl); });
	}

#define ADD_SEARCH_USERACTION(name)                                                                      \
	qcbSearchUserAction->addItem(Search::SearchDialog::toString(Search::SearchDialog::UserAction::name), \
								 static_cast< int >(Search::SearchDialog::UserAction::name))
	ADD_SEARCH_USERACTION(NONE);
	ADD_SEARCH_USERACTION(JOIN);
#undef ADD_SEARCH_USERACTION
#define ADD_SEARCH_CHANNELACTION(name)                                                                         \
	qcbSearchChannelAction->addItem(Search::SearchDialog::toString(Search::SearchDialog::ChannelAction::name), \
									static_cast< int >(Search::SearchDialog::ChannelAction::name))
	ADD_SEARCH_CHANNELACTION(NONE);
	ADD_SEARCH_CHANNELACTION(JOIN);
#undef ADD_SEARCH_CHANNELACTION
}

QString LookConfig::title() const {
	return tr("User Interface");
}

void LookConfig::qbBackgroundColor_clicked() {
	QColor color = QColorDialog::getColor(Qt::white, this, tr("Choose a Color"));
	if (color.isValid()) {
		talkinguiBackgroundSet(color);
	}
}

void LookConfig::talkinguiBackgroundSet(QColor color) {
	selectedBackgroundColor = color;
	QString style           = QString("background-color: %1;").arg(color.name());
	qccolorPreview->setStyleSheet(style);
	swBackgroundColor->setCurrentIndex(0);
	qlBackgroundColor->setBuddy(qbClearBackgroundColor);
}

void LookConfig::talkinguiBackgroundCleared() {
	selectedBackgroundColor = std::nullopt;
	swBackgroundColor->setCurrentIndex(1);
	qlBackgroundColor->setBuddy(qbBackgroundColor);
}

const QString &LookConfig::getName() const {
	return LookConfig::name;
}

QIcon LookConfig::icon() const {
	return QIcon(QLatin1String("skin:config_ui.png"));
}


static void selectThemeStyle(const std::optional< ThemeInfo::StyleInfo > &configured, QListWidget *gallery) {
	gallery->setCurrentRow(0);
	if (configured) {
		for (int i = 0; i < gallery->count(); ++i) {
			if (gallery->item(i)->data(Qt::UserRole).value< ThemeInfo::StyleInfo >() == *configured) {
				gallery->setCurrentRow(i);
				break;
			}
		}
	}
	if (gallery->currentItem()) {
		gallery->scrollToItem(gallery->currentItem(), QAbstractItemView::PositionAtCenter);
	}
}

void LookConfig::setActiveThemes(const std::optional< ThemeInfo::StyleInfo > configuredStyle,
								 const std::optional< ThemeInfo::StyleInfo > configuredDarkStyle) {
	selectThemeStyle(configuredStyle, lightGallery);
	selectThemeStyle(configuredDarkStyle, darkGallery);
	filterThemes();
}

void LookConfig::filterThemes() {
	const bool found = lightGallery->filter(themeSearch->text());
	darkGallery->filter(themeSearch->text());
	noThemes->setVisible(!found);
}

void LookConfig::reloadThemes(const ThemeMap &themes) {
	lightGallery->clear();
	darkGallery->clear();
	for (const auto &theme : themes) {
		for (const auto &style : theme.styles) {
			const QString label = theme.name + QLatin1Char(' ') + style.name;
			const QIcon preview(style.preview.exists() ? style.preview.filePath() : QLatin1String("skin:mumble.svg"));
			auto *item = new QListWidgetItem(preview, label, lightGallery);
			item->setData(Qt::UserRole, QVariant::fromValue(style));
			item->setToolTip(label.toHtmlEscaped());
			darkGallery->addItem(item->clone());
		}
	}
}

// Populate the full list only for the language picker and detailed editor.
// Measuring all scripts forces the platform to discover many fallback fonts.
void LookConfig::populateLanguages() {
	if (m_languagesLoaded)
		return;
	m_languagesLoaded = true;
	const QSignalBlocker blocker(qcbLanguage);
	const QString selected = qcbLanguage->currentData().toString();
	while (qcbLanguage->count() > 1)
		qcbLanguage->removeItem(1);
	QDir d(QLatin1String(":"), QLatin1String("mumble_*.qm"), QDir::Name, QDir::Files);
	for (const QString &key : d.entryList()) {
		QString cc        = key.mid(7, key.indexOf(QLatin1Char('.')) - 7);
		QLocale tmpLocale = QLocale(cc);

		// If there is no native language name, use the locale
		QString displayName = cc;
		if (!tmpLocale.nativeLanguageName().isEmpty()) {
			displayName = QString(QLatin1String("%1 (%2)")).arg(tmpLocale.nativeLanguageName()).arg(cc);
		} else if (cc == QLatin1String("eo")) {
			// Can't initialize QLocale for a countryless language (QTBUG-8452, QTBUG-14592).
			// We only have one so special case it.
			displayName = QLatin1String("Esperanto (eo)");
		}

		qcbLanguage->addItem(displayName, QVariant(cc));
	}

	qcbLanguage->setCurrentIndex(qMax(0, qcbLanguage->findData(selected)));
}

void LookConfig::showEvent(QShowEvent *event) {
	populateLanguages();
	ConfigWidget::showEvent(event);
}

void LookConfig::load(const Settings &r) {
	if (!m_languagesLoaded) {
		if (qcbLanguage->count() > 1)
			qcbLanguage->removeItem(1);
		if (!r.qsLanguage.isEmpty())
			qcbLanguage->addItem(QLocale(r.qsLanguage).nativeLanguageName(), r.qsLanguage);
	}
	loadComboBox(qcbLanguage, 0);
	loadComboBox(qcbChannelDrag, 0);
	loadComboBox(qcbUserDrag, 0);

	setStyleType(r.styleType);
	for (int i = 0; i < qcbLanguage->count(); i++) {
		if (qcbLanguage->itemData(i).toString() == r.qsLanguage) {
			loadComboBox(qcbLanguage, i);
			break;
		}
	}

	loadComboBox(qcbAlwaysOnTop, r.aotbAlwaysOnTop);

	loadComboBox(qcbExpand, r.ceExpand);
	loadComboBox(qcbChannelDrag, r.ceChannelDrag);
	loadComboBox(qcbUserDrag, r.ceUserDrag);
	loadCheckBox(qcbUsersTop, r.bUserTop);

	loadComboBox(qcbQuitBehavior, static_cast< int >(r.quitBehavior));

	loadCheckBox(qcbEnableDeveloperMenu, r.bEnableDeveloperMenu);
	loadCheckBox(qcbLockLayout, (r.wlWindowLayout == Settings::LayoutCustom) && r.bLockLayout);
	loadCheckBox(qcbRestoreWindowState, !r.preventWindowStates);
	loadCheckBox(qcbCustomTitleBar, r.bCustomTitleBar);
	loadCheckBox(qcbSidebarLayout, r.bSidebarLayout);
	qcbLockLayout->setVisible(!r.bSidebarLayout && r.wlWindowLayout == Settings::LayoutCustom);
	qcbShowTransmitModeComboBox->setVisible(!r.bSidebarLayout);
	loadCheckBox(qcbHideTray, r.bHideInTray);
	loadCheckBox(qcbStateInTray, r.bStateInTray);
	loadCheckBox(qcbShowUserCount, r.bShowUserCount);
	loadCheckBox(qcbShowVolumeAdjustments, r.bShowVolumeAdjustments);
	loadCheckBox(qcbShowNicknamesOnly, r.bShowNicknamesOnly);
	loadCheckBox(qcbShowContextMenuInMenuBar, r.bShowContextMenuInMenuBar);
	loadCheckBox(qcbShowTransmitModeComboBox, r.bShowTransmitModeComboBox);
	loadCheckBox(qcbHighContrast, r.bHighContrast);
	loadCheckBox(qcbChatBarUseSelection, r.bChatBarUseSelection);
	loadCheckBox(qcbFilterHidesEmptyChannels, r.bFilterHidesEmptyChannels);

	const auto themes = Themes::getThemes();
	reloadThemes(themes);
	const std::optional< ThemeInfo::StyleInfo > configuredStyle     = Themes::getThemeStyle(r, false, themes);
	const std::optional< ThemeInfo::StyleInfo > configuredDarkStyle = Themes::getThemeStyle(r, true, themes);
	setActiveThemes(configuredStyle, configuredDarkStyle);

	loadCheckBox(qcbUsersAlwaysVisible, r.talkingUI_UsersAlwaysVisible);
	loadCheckBox(qcbLocalUserVisible, r.bTalkingUI_LocalUserStaysVisible);
	loadCheckBox(qcbAbbreviateChannelNames, r.bTalkingUI_AbbreviateChannelNames);
	loadCheckBox(qcbAbbreviateCurrentChannel, r.bTalkingUI_AbbreviateCurrentChannel);
	loadCheckBox(qcbShowLocalListeners, r.bTalkingUI_ShowLocalListeners);
	loadCheckBox(qcbCtrlScrollLocalVolAdj, r.ctrlScrollLocalVolAdj);
	qsbRelFontSize->setValue(r.iTalkingUI_RelativeFontSize);
	qsbSilentUserLifetime->setValue(r.iTalkingUI_SilentUserLifeTime);
	qsbChannelHierarchyDepth->setValue(r.iTalkingUI_ChannelHierarchyDepth);
	qsbMaxNameLength->setValue(r.iTalkingUI_MaxChannelNameLength);
	qsbPrefixCharCount->setValue(r.iTalkingUI_PrefixCharCount);
	qsbPostfixCharCount->setValue(r.iTalkingUI_PostfixCharCount);
	qleAbbreviationReplacement->setText(r.qsTalkingUI_AbbreviationReplacement);
	if (r.talkingUI_BackgroundColor.has_value()) {
		talkinguiBackgroundSet(*r.talkingUI_BackgroundColor);
	} else {
		talkinguiBackgroundCleared();
	}

	qleChannelSeparator->setText(r.qsHierarchyChannelSeparator);

	loadComboBox(qcbSearchUserAction, static_cast< int >(r.searchUserAction));
	loadComboBox(qcbSearchChannelAction, static_cast< int >(r.searchChannelAction));
}

void LookConfig::save() const {
	const QString oldLanguage = s.qsLanguage;
	if (qcbLanguage->currentIndex() == 0)
		s.qsLanguage = QString();
	else
		s.qsLanguage = qcbLanguage->itemData(qcbLanguage->currentIndex()).toString();

	if (s.qsLanguage != oldLanguage) {
		s.requireRestartToApply = true;
	}

	s.ceExpand      = static_cast< Settings::ChannelExpand >(qcbExpand->currentIndex());
	s.ceChannelDrag = static_cast< Settings::ChannelDrag >(qcbChannelDrag->currentIndex());
	s.ceUserDrag    = static_cast< Settings::ChannelDrag >(qcbUserDrag->currentIndex());

	if (qcbUsersTop->isChecked() != s.bUserTop) {
		s.bUserTop              = qcbUsersTop->isChecked();
		s.requireRestartToApply = true;
	}

	s.aotbAlwaysOnTop           = static_cast< Settings::AlwaysOnTopBehaviour >(qcbAlwaysOnTop->currentIndex());
	s.quitBehavior              = static_cast< QuitBehavior >(qcbQuitBehavior->currentIndex());
	s.bEnableDeveloperMenu      = qcbEnableDeveloperMenu->isChecked();
	s.bLockLayout               = qcbLockLayout->isChecked();
	s.preventWindowStates       = !qcbRestoreWindowState->isChecked();
	s.bCustomTitleBar           = qcbCustomTitleBar->isChecked();
	s.bSidebarLayout            = qcbSidebarLayout->isChecked();
	s.bHideInTray               = qcbHideTray->isChecked();
	s.bStateInTray              = qcbStateInTray->isChecked();
	s.bShowUserCount            = qcbShowUserCount->isChecked();
	s.bShowVolumeAdjustments    = qcbShowVolumeAdjustments->isChecked();
	s.bShowNicknamesOnly        = qcbShowNicknamesOnly->isChecked();
	s.bShowContextMenuInMenuBar = qcbShowContextMenuInMenuBar->isChecked();
	s.bShowTransmitModeComboBox = qcbShowTransmitModeComboBox->isChecked();
	s.bHighContrast             = qcbHighContrast->isChecked();
	s.bChatBarUseSelection      = qcbChatBarUseSelection->isChecked();
	s.bFilterHidesEmptyChannels = qcbFilterHidesEmptyChannels->isChecked();

	StyleType styleType = getStyleType();
	if (s.styleType != styleType) {
		s.requireThemeApplication = true;
	}
	s.styleType = styleType;

	QVariant themeData = lightGallery->currentIndex().data(Qt::UserRole);
	if (themeData.isValid()) {
		s.requireThemeApplication |= Themes::setConfiguredStyle(s, themeData.value< ThemeInfo::StyleInfo >());
	}

	QVariant darkThemeData = darkGallery->currentIndex().data(Qt::UserRole);
	if (darkThemeData.isValid()) {
		s.requireThemeApplication |= Themes::setConfiguredDarkStyle(s, darkThemeData.value< ThemeInfo::StyleInfo >());
	}

	s.talkingUI_UsersAlwaysVisible        = qcbUsersAlwaysVisible->isChecked();
	s.bTalkingUI_LocalUserStaysVisible    = qcbLocalUserVisible->isChecked();
	s.bTalkingUI_AbbreviateChannelNames   = qcbAbbreviateChannelNames->isChecked();
	s.bTalkingUI_AbbreviateCurrentChannel = qcbAbbreviateCurrentChannel->isChecked();
	s.bTalkingUI_ShowLocalListeners       = qcbShowLocalListeners->isChecked();
	s.ctrlScrollLocalVolAdj               = qcbCtrlScrollLocalVolAdj->isChecked();
	s.iTalkingUI_RelativeFontSize         = qsbRelFontSize->value();
	s.iTalkingUI_SilentUserLifeTime       = qsbSilentUserLifetime->value();
	s.iTalkingUI_ChannelHierarchyDepth    = qsbChannelHierarchyDepth->value();
	s.iTalkingUI_MaxChannelNameLength     = qsbMaxNameLength->value();
	s.iTalkingUI_PrefixCharCount          = qsbPrefixCharCount->value();
	s.iTalkingUI_PostfixCharCount         = qsbPostfixCharCount->value();
	s.qsTalkingUI_AbbreviationReplacement = qleAbbreviationReplacement->text();
	s.talkingUI_BackgroundColor           = selectedBackgroundColor;

	s.qsHierarchyChannelSeparator = qleChannelSeparator->text();

	s.searchUserAction = static_cast< Search::SearchDialog::UserAction >(qcbSearchUserAction->currentData().toInt());
	s.searchChannelAction =
		static_cast< Search::SearchDialog::ChannelAction >(qcbSearchChannelAction->currentData().toInt());
}

void LookConfig::accept() const {
	Global::get().mw->setShowDockTitleBars((Global::get().s.wlWindowLayout == Settings::LayoutCustom)
										   && !Global::get().s.bLockLayout);
}

StyleType LookConfig::getStyleType() const {
	if (followSystem->isChecked()) {
		return StyleType::Auto;
	}
	return themePages->currentWidget() == darkPage ? StyleType::Dark : StyleType::Light;
}

void LookConfig::setStyleType(StyleType styleType) const {
	const bool automatic = styleType == StyleType::Auto;
	followSystem->setChecked(automatic);
	themePages->tabBar()->setVisible(automatic);
	const bool dark = automatic ? Themes::detectSystemDarkTheme() : styleType == StyleType::Dark;
	themePages->setCurrentWidget(dark ? darkPage : lightPage);
}

void LookConfig::themeDirectoryChanged() {
	auto toOptionalStyle = [](const QVariant &variant) -> std::optional< ThemeInfo::StyleInfo > {
		return variant.isNull() ? std::nullopt : std::optional(variant.value< ThemeInfo::StyleInfo >());
	};

	const std::optional< ThemeInfo::StyleInfo > configuredStyle =
		toOptionalStyle(lightGallery->currentIndex().data(Qt::UserRole));
	const std::optional< ThemeInfo::StyleInfo > configuredDarkStyle =
		toOptionalStyle(darkGallery->currentIndex().data(Qt::UserRole));

	reloadThemes(Themes::getThemes());
	setActiveThemes(configuredStyle, configuredDarkStyle);
}

void LookConfig::on_qcbAbbreviateChannelNames_stateChanged(int state) {
	bool abbreviateNames = (state == Qt::Checked) || (state == Qt::PartiallyChecked);

	// Only enable the abbreviation related settings if abbreviation is actually enabled
	qcbAbbreviateCurrentChannel->setEnabled(abbreviateNames);
	qsbChannelHierarchyDepth->setEnabled(abbreviateNames);
	qsbMaxNameLength->setEnabled(abbreviateNames);
	qsbPrefixCharCount->setEnabled(abbreviateNames);
	qsbPostfixCharCount->setEnabled(abbreviateNames);
	qleAbbreviationReplacement->setEnabled(abbreviateNames);
}

void LookConfig::on_qcbUsersAlwaysVisible_stateChanged(int state) {
	bool usersAlwaysVisible = state == Qt::Checked;

	// Only enable the local user visibility setting when all users are not always visible
	qcbLocalUserVisible->setEnabled(!usersAlwaysVisible);
	// Only enable the user visibility timeout settings when all users are not always visible
	qsbSilentUserLifetime->setEnabled(!usersAlwaysVisible);
}
