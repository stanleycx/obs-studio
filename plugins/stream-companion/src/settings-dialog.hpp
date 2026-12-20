#pragma once

#include "companion-config.hpp"

#include <QDialog>
#include <QMap>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	SettingsDialog(const CompanionConfig &config, QWidget *parent = nullptr);

	CompanionConfig editedConfig() const;

private:
	QWidget *buildAccountsTab();
	QWidget *buildPlatformBox(Platform platform, QWidget *parent);
	QWidget *buildAppsBox(QWidget *parent);
	QWidget *buildCommandsTab();
	QWidget *buildAlertsTab();
	void addCommandRow(const ChatCommand &cmd);
	void refreshAccount(Platform platform);
	AppCredentials editedApps() const;

	CompanionConfig initial;

	struct PlatformWidgets {
		QCheckBox *enabled = nullptr;
		QLabel *account = nullptr;
		QLabel *status = nullptr;
		QPushButton *loginButton = nullptr;
		QLineEdit *channel = nullptr;
		QLineEdit *chatroom = nullptr; /* Kick */
	};
	QMap<Platform, PlatformWidgets> platformWidgets;

	QLineEdit *manualLoginEdit = nullptr;
	QLineEdit *manualTokenEdit = nullptr;
	QCheckBox *autoConnectCheck = nullptr;

	QLineEdit *twitchClientIdEdit = nullptr;
	QLineEdit *youtubeClientIdEdit = nullptr;
	QLineEdit *youtubeClientSecretEdit = nullptr;
	QLineEdit *kickClientIdEdit = nullptr;
	QLineEdit *kickClientSecretEdit = nullptr;

	QCheckBox *commandsEnabledCheck = nullptr;
	QTableWidget *commandsTable = nullptr;

	QCheckBox *followsCheck = nullptr;
	QCheckBox *subsCheck = nullptr;
	QCheckBox *giftsCheck = nullptr;
	QCheckBox *raidsCheck = nullptr;
	QCheckBox *bitsCheck = nullptr;
	QCheckBox *tipsCheck = nullptr;
};
