#pragma once

#include "chat-commands.hpp"
#include "companion-config.hpp"
#include "twitch-chat-client.hpp"

#include <QObject>
#include <QPointer>

class ChatDock;

/* Chef d'orchestre du plugin : relie le client de chat, les commandes,
 * le dock et les sources « Alertes ». Vit dans le thread de l'interface. */
class StreamCompanion : public QObject {
	Q_OBJECT

public:
	explicit StreamCompanion(QObject *parent = nullptr);

	static StreamCompanion *instance();

	const CompanionConfig &config() const { return currentConfig; }
	void applyConfig(const CompanionConfig &config);

	TwitchChatClient *chatClient() { return &client; }

	void connectChat();
	void disconnectChat();
	void sendChatMessage(const QString &text);
	void triggerAlert(const StreamAlert &alert, bool isTest);
	void openSettings(QWidget *parent = nullptr);

	void onStreamingStarted();
	void onStreamingStopped();
	void shutdown();

signals:
	void messageForDock(const ChatMessage &message);
	void configChanged();

private:
	void onIncomingMessage(const ChatMessage &message);
	void onIncomingAlert(const StreamAlert &alert);
	void runCommands(const ChatMessage &message);
	bool postToChat(const QString &text);
	bool alertEnabled(AlertType type) const;

	CompanionConfig currentConfig;
	TwitchChatClient client;
	ChatCommandEngine commands;
	ChatMessage lastSent;
};
