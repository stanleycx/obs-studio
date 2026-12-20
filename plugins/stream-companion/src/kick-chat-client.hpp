#pragma once

#include "chat-platform.hpp"

#include <QTimer>

class WebSocketClient;

/* Chat Kick :
 * - lecture via le WebSocket Pusher public utilisé par kick.com (pas d'API
 *   officielle de lecture en direct : l'API officielle n'envoie les
 *   évènements que par webhook, impossible sans serveur),
 * - envoi via l'API officielle (POST /public/v1/chat, scope chat:write). */
class KickChatClient : public ChatPlatformClient {
	Q_OBJECT

public:
	explicit KickChatClient(QObject *parent = nullptr);

	Platform platform() const override { return Platform::Kick; }

	/* slug vide = chaîne du compte connecté. chatroomId : forçage manuel. */
	void start(const QString &slug, const QString &chatroomId);
	void stop() override;

	bool canSend() const override;
	bool sendMessage(const QString &text) override;

private:
	void lookupChannel();
	void openPusher();
	void onPusherMessage(const QString &text);
	void scheduleReconnect(const QString &detail);

	WebSocketClient *ws = nullptr;
	QTimer pingTimer;
	QTimer reconnectTimer;
	QString slug;
	QString chatroomId;
	QString channelId;
	QString broadcasterUserId;
	bool running = false;
	int attempts = 0;
	quint64 generation = 0;
};
