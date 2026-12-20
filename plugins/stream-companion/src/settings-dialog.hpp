#pragma once

#include "companion-config.hpp"

#include <QDialog>

class QCheckBox;
class QLineEdit;
class QTableWidget;

class SettingsDialog : public QDialog {
	Q_OBJECT

public:
	SettingsDialog(const CompanionConfig &config, QWidget *parent = nullptr);

	CompanionConfig editedConfig() const;

private:
	QWidget *buildTwitchTab();
	QWidget *buildCommandsTab();
	QWidget *buildAlertsTab();
	void addCommandRow(const ChatCommand &cmd);

	CompanionConfig initial;

	QLineEdit *channelEdit = nullptr;
	QLineEdit *loginEdit = nullptr;
	QLineEdit *tokenEdit = nullptr;
	QCheckBox *autoConnectCheck = nullptr;

	QCheckBox *commandsEnabledCheck = nullptr;
	QTableWidget *commandsTable = nullptr;

	QCheckBox *followsCheck = nullptr;
	QCheckBox *subsCheck = nullptr;
	QCheckBox *giftsCheck = nullptr;
	QCheckBox *raidsCheck = nullptr;
	QCheckBox *bitsCheck = nullptr;
};
