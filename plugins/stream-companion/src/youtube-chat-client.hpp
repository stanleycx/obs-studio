#pragma once

#include "chat-platform.hpp"

#include <QTimer>

/* Chat YouTube via l'API Data v3 (compte connecté requis) :
 * - trouve le chat du live en cours (liveBroadcasts, ou une vidéo précise),
 * - interroge liveChatMessages.list au rythme demandé par YouTube,
 * - envoie via liveChatMessages.insert.
 * Attention au quota : 10 000 unités/jour par défaut, 5 unités par lecture. */
class YouTubeChatClient : public ChatPlatformClient {
	Q_OBJECT

public:
	explicit YouTubeChatClient(QObject *parent = nullptr);

	Platform platform() const override { return Platform::YouTube; }

	/* videoOrUrl vide = live en cours de la chaîne connectée. */
	void start(const QString &videoOrUrl);
	void stop() override;

	bool canSend() const override;
	bool sendMessage(const QString &text) override;

private:
	void findLiveChat();
	void poll();
	void handleItem(const QJsonObject &item, bool initial);
	void retryLater(const QString &detail, int seconds);
	QString token() const;

	QString videoId;
	QString liveChatId;
	QString pageToken;
	QString ownChannelId;
	QTimer pollTimer;
	bool running = false;
	bool firstPage = true;
	bool retriedAuth = false;
	quint64 generation = 0;
};
