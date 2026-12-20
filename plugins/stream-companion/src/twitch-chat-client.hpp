#pragma once

#include "companion-types.hpp"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSslSocket>
#include <QTimer>

/* Client IRC Twitch minimaliste (irc.chat.twitch.tv, TLS port 6697).
 * - Avec login + jeton : lecture et envoi de messages.
 * - Sans jeton : connexion anonyme « justinfan », lecture seule.
 * Les subs, gift subs, raids et bits arrivent par IRC (USERNOTICE / tag bits).
 * Les follows ne passent PAS par IRC : il faudra EventSub (étape suivante). */
class TwitchChatClient : public QObject {
	Q_OBJECT

public:
	enum class State {
		Disconnected = 1,
		Connecting = 2,
		Connected = 3,
	};
	Q_ENUM(State)

	explicit TwitchChatClient(QObject *parent = nullptr);
	~TwitchChatClient() override;

	void connectToChannel(const QString &channel, const QString &login, const QString &token);
	void disconnectFromChannel();

	bool canSend() const;
	bool sendMessage(const QString &text);

	State state() const { return currentState; }
	QString channel() const { return currentChannel; }

signals:
	void stateChanged(TwitchChatClient::State state, const QString &detail);
	void messageReceived(const ChatMessage &message);
	void alertReceived(const StreamAlert &alert);

private slots:
	void onConnected();
	void onReadyRead();
	void onSocketError();
	void onDisconnected();

private:
	void handleLine(const QString &line);
	void sendRaw(const QString &line);
	void setState(State state, const QString &detail = QString());
	void scheduleReconnect();
	void openSocket();

	static QHash<QString, QString> parseTags(const QString &raw);
	static ChatRole roleFromBadges(const QString &badges);

	QSslSocket *socket = nullptr;
	QTimer pingTimer;
	QTimer reconnectTimer;
	QByteArray buffer;
	State currentState = State::Disconnected;
	QString currentChannel;
	QString currentLogin;
	QString currentToken;
	bool anonymous = true;
	bool wantConnected = false;
	int reconnectAttempts = 0;
};
