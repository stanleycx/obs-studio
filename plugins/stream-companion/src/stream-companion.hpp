#pragma once

#include "accounts.hpp"
#include "chat-commands.hpp"
#include "chat-platform.hpp"
#include "companion-config.hpp"

#include <QList>
#include <QObject>

#include <optional>

class TwitchChatClient;
class YouTubeChatClient;
class KickChatClient;

/* Chef d'orchestre du plugin : comptes, clients de chat (Twitch, YouTube,
 * Kick), commandes, dock et sources « Alertes ». Thread de l'interface. */
class StreamCompanion : public QObject {
	Q_OBJECT

public:
	explicit StreamCompanion(QObject *parent = nullptr);

	static StreamCompanion *instance();

	const CompanionConfig &config() const { return currentConfig; }
	void applyConfig(const CompanionConfig &config);

	AccountStore *accounts() { return accountStore; }
	ChatPlatformClient *client(Platform platform) const;
	QList<ChatPlatformClient *> enabledClients() const;

	void connectAll();
	void disconnectAll();
	void connectPlatform(Platform platform);
	bool anyActive() const;

	/* target vide = toutes les plateformes connectées qui peuvent écrire. */
	void sendChatMessage(const QString &text, std::optional<Platform> target);
	void triggerAlert(const StreamAlert &alert, bool isTest);
	void openSettings(QWidget *parent = nullptr);

	void onStreamingStarted();
	void onStreamingStopped();
	void shutdown();

signals:
	void messageForDock(const ChatMessage &message);
	void configChanged();
	void platformStateChanged(Platform platform, ChatPlatformClient::State state, const QString &detail);

private:
	void onIncomingMessage(const ChatMessage &message);
	void onIncomingAlert(const StreamAlert &alert);
	void runCommands(const ChatMessage &message, const QList<Platform> &replyTo);
	QList<Platform> postToChat(const QString &text, const QList<Platform> &targets);
	bool alertEnabled(AlertType type) const;
	void systemNote(const QString &text, Platform platform = Platform::Twitch);

	CompanionConfig currentConfig;
	AccountStore *accountStore = nullptr;
	TwitchChatClient *twitch = nullptr;
	YouTubeChatClient *youtube = nullptr;
	KickChatClient *kick = nullptr;
	ChatCommandEngine commands;
};
