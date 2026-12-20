#pragma once

#include "chat-platform.hpp"
#include "companion-types.hpp"

#include <QMap>
#include <QPointer>
#include <QWidget>

class QComboBox;
class QHBoxLayout;
class QLabel;
class QLineEdit;
class QTextBrowser;
class QToolButton;
class StreamCompanion;

/* Dock « Chat » unifié : messages de toutes les plateformes, envoi vers une
 * plateforme ou toutes, état de chaque connexion, accès aux réglages et aux
 * alertes de test. */
class ChatDock : public QWidget {
	Q_OBJECT

public:
	ChatDock(StreamCompanion *companion, QWidget *parent = nullptr);

private slots:
	void appendMessage(const ChatMessage &message);
	void onPlatformState(Platform platform, ChatPlatformClient::State state, const QString &detail);
	void onSubmit();
	void onConnectToggled();
	void refresh();

private:
	QString formatMessage(const ChatMessage &message) const;
	QColor nameColor(const ChatMessage &message) const;
	void updateSendState();

	QPointer<StreamCompanion> companion;
	QHBoxLayout *statusLayout = nullptr;
	QMap<Platform, QLabel *> statusChips;
	QLabel *emptyLabel = nullptr;
	QToolButton *connectButton = nullptr;
	QToolButton *alertsButton = nullptr;
	QToolButton *settingsButton = nullptr;
	QTextBrowser *log = nullptr;
	QComboBox *targetCombo = nullptr;
	QLineEdit *input = nullptr;
};
