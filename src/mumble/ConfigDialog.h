// Copyright The Mumble Developers. All rights reserved.
// Use of this source code is governed by a BSD-style license
// that can be found in the LICENSE file at the root of the
// Mumble source tree or at <https://www.mumble.info/LICENSE>.

#ifndef MUMBLE_MUMBLE_CONFIGDIALOG_H_
#define MUMBLE_MUMBLE_CONFIGDIALOG_H_

#include "ConfigWidget.h"
#include "Settings.h"

#include "ui_ConfigDialog.h"

#include <QPointer>
#include <QtCore/QMutex>

class ConfigDialog : public QDialog, public Ui::ConfigDialog {
private:
	Q_OBJECT
	Q_DISABLE_COPY(ConfigDialog)

	void showHome();
	void openCategory(int row);
	ConfigWidget *loadPage(int priority);
	void openDetails(int priority);
	void markChanged();
	QHash< ConfigWidget *, QVariantList > m_savedValues;
	QWidget *m_confirm    = nullptr;

	bool m_dirty     = false;
	bool m_searching = false;
	int m_category   = -1;
	int m_details    = -1;
	QToolButton *m_searchButton;
	QToolButton *m_closeButton;
	QWidget *m_quick = nullptr;
	void updateNavigation();
	QColor m_panelBackground;
	void setPanelColors(const QPalette &colors);
	void paintEvent(QPaintEvent *) override;
	void beginTransition(QWidget *from);
	void animatePage(QWidget *page, int direction);
	void positionPanel();
	void updatePanelMask();
	void filterPages(const QString &text);
	void resizeEvent(QResizeEvent *event) override;
	void keyPressEvent(QKeyEvent *event) override;
	bool eventFilter(QObject *object, QEvent *event) override;
	QWidget *m_shade = nullptr;
	QPointer< QWidget > m_snapshot;

protected:
	static QMutex s_existingWidgetsMutex;
	static QHash< QString, ConfigWidget * > s_existingWidgets;
	QHash< ConfigWidget *, QWidget * > qhPages;
	QMap< int, ConfigWidget * > qmWidgets;
	void updateListView();

	Settings s;

public:
	explicit ConfigDialog(QWidget *p);
	int execPanel();
	~ConfigDialog() Q_DECL_OVERRIDE;

	/// @returns The pointer to the existing ConfigWidget with the given name or nullptr,
	/// 	if no such widget exists.
	static ConfigWidget *getConfigWidget(const QString &name);

signals:
	/// Emitted whenever the settings dialog has been accepted. For potential slots this
	/// means that the settings potentially have changed.
	void settingsAccepted();
	void editProfileRequested();

public:
	QList< QAction * > sharingActions;
public slots:
	void on_pageButtonBox_clicked(QAbstractButton *);
	void on_dialogButtonBox_clicked(QAbstractButton *);

	void reject() override;
	void apply();
	void accept() Q_DECL_OVERRIDE;
};

#endif
