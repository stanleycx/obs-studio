#pragma once

#include "account-bridge.hpp"
#include "multistream-config.hpp"

#include <QDialog>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

/* Fenêtre d'ajout / de modification d'une destination. */
class DestinationDialog : public QDialog {
	Q_OBJECT

public:
	DestinationDialog(const Destination &destination, QWidget *parent = nullptr);

	Destination destination() const;

private:
	void onPlatformChanged();
	void onFetchClicked();
	void updateAccountHint();

	Destination initial;
	QComboBox *platformCombo = nullptr;
	QLineEdit *labelEdit = nullptr;
	QComboBox *serverCombo = nullptr;
	QLineEdit *keyEdit = nullptr;
	QPushButton *showKeyButton = nullptr;
	QPushButton *keyPageButton = nullptr;
	QPushButton *fetchButton = nullptr;
	QLabel *accountLabel = nullptr;
	QLabel *platformHint = nullptr;
	StreamKeyFetcher fetcher;
};
