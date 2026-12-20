#pragma once

#include "companion-types.hpp"
#include "twitch-chat-client.hpp"

#include <QPointer>
#include <QWidget>

class QLabel;
class QLineEdit;
class QTextBrowser;
class QToolButton;
class StreamCompanion;

/* Dock « Chat » : lecture du chat, envoi de messages, état de connexion,
 * accès rapide aux réglages et aux alertes de test. */
class ChatDock : public QWidget {
	Q_OBJECT

public:
	ChatDock(StreamCompanion *companion, QWidget *parent = nullptr);

private slots:
	void appendMessage(const ChatMessage &message);
	void onStateChanged(TwitchChatClient::State state, const QString &detail);
	void onSubmit();
	void onConnectToggled();
	void refreshHeader();

private:
	QString formatMessage(const ChatMessage &message) const;
	QColor nameColor(const ChatMessage &message) const;

	QPointer<StreamCompanion> companion;
	QLabel *statusDot = nullptr;
	QLabel *channelLabel = nullptr;
	QToolButton *connectButton = nullptr;
	QToolButton *alertsButton = nullptr;
	QToolButton *settingsButton = nullptr;
	QTextBrowser *log = nullptr;
	QLineEdit *input = nullptr;
};
