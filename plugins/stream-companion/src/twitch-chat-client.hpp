#pragma once

#include "chat-platform.hpp"

#include <QHash>
#include <QPointer>
#include <QSslSocket>
#include <QTimer>

class WebSocketClient;

/* Client de chat Twitch :
 * - IRC (irc.chat.twitch.tv, TLS 6697) pour lire et écrire. Avec login + jeton :
 *   lecture/écriture ; sans jeton : anonyme « justinfan », lecture seule.
 *   Subs, gift subs, raids et bits arrivent par IRC (USERNOTICE / tag bits).
 * - EventSub WebSocket pour les follows (compte connecté = propriétaire de la
 *   chaîne, scope moderator:read:followers, Client-Id requis). */
class TwitchChatClient : public ChatPlatformClient {
	Q_OBJECT

public:
	explicit TwitchChatClient(QObject *parent = nullptr);
	~TwitchChatClient() override;

	Platform platform() const override { return Platform::Twitch; }

	/* userId + clientId non vides : active EventSub (follows). */
	void start(const QString &channel, const QString &login, const QString &token,
		   const QString &userId = QString(), const QString &clientId = QString());
	void stop() override;

	bool canSend() const override;
	bool sendMessage(const QString &text) override;

	QString channel() const { return currentChannel; }

private slots:
	void onConnected();
	void onReadyRead();
	void onSocketError();
	void onDisconnected();

private:
	void handleLine(const QString &line);
	void sendRaw(const QString &line);
	void scheduleReconnect();
	void openSocket();

	void startEventSub(const QUrl &url);
	void onEventSubMessage(const QString &text);
	void subscribeFollows(const QString &sessionId);

	static QHash<QString, QString> parseTags(const QString &raw);
	static ChatRole roleFromBadges(const QString &badges);

	QSslSocket *socket = nullptr;
	QTimer pingTimer;
	QTimer reconnectTimer;
	QByteArray buffer;
	QString currentChannel;
	QString currentLogin;
	QString currentToken;
	QString currentUserId;
	QString currentClientId;
	bool anonymous = true;
	bool wantConnected = false;
	int reconnectAttempts = 0;

	WebSocketClient *eventSub = nullptr;
	QTimer eventSubWatchdog;
	int eventSubKeepalive = 30;
};
