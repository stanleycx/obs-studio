#pragma once

#include "companion-config.hpp"

#include <QDateTime>
#include <QHash>
#include <optional>

/* Évalue les messages du chat et produit la réponse d'une commande. */
class ChatCommandEngine {
public:
	void setCommands(const QList<ChatCommand> &commands, bool enabled);

	/* Renvoie la réponse à envoyer, ou rien si le message n'est pas une
	 * commande, si le rôle est insuffisant ou si la commande est en cooldown. */
	std::optional<QString> handle(const ChatMessage &message, const QString &channel);

	void setStreamStart(const QDateTime &start) { streamStart = start; }

private:
	QString expand(const ChatCommand &cmd, const ChatMessage &message, const QString &args, const QString &channel,
		       int count) const;
	QString uptimeText() const;

	QList<ChatCommand> commands;
	bool enabled = true;
	QHash<QString, QDateTime> lastUsed;
	QHash<QString, int> usageCount;
	QDateTime streamStart;
};
