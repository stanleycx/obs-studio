#pragma once

#include "companion-types.hpp"

#include <QColor>
#include <QList>
#include <QString>

struct ChatCommand {
	QString trigger;  /* ex. "!discord" (sans espace, insensible à la casse) */
	QString response; /* variables : {user} {args} {channel} {uptime} {count} */
	ChatRole minRole = ChatRole::Everyone;
	int cooldownSeconds = 10;
	bool enabled = true;
};

struct CompanionConfig {
	/* Connexion Twitch.
	 * HYPOTHÈSE v1 : jeton OAuth collé à la main (scopes chat:read chat:edit).
	 * Sans jeton, connexion anonyme en lecture seule. */
	QString twitchChannel;
	QString twitchLogin;
	QString twitchToken;
	bool autoConnect = true;

	bool commandsEnabled = true;
	QList<ChatCommand> commands;

	/* Types d'alertes relayés vers les sources « Alertes ». */
	bool alertSubs = true;
	bool alertGifts = true;
	bool alertRaids = true;
	bool alertBits = true;
	bool alertFollows = true;

	static CompanionConfig defaults();
};

namespace CompanionConfigStore {
CompanionConfig load();
void save(const CompanionConfig &config);
} // namespace CompanionConfigStore

QString roleToKey(ChatRole role);
ChatRole roleFromKey(const QString &key);
