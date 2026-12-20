#pragma once

#include "companion-types.hpp"

#include <QColor>
#include <QMap>
#include <QList>
#include <QString>

struct ChatCommand {
	QString trigger;  /* ex. "!discord" (sans espace, insensible à la casse) */
	QString response; /* variables : {user} {args} {channel} {uptime} {count} {commands} {platform} */
	ChatRole minRole = ChatRole::Everyone;
	int cooldownSeconds = 10;
	bool enabled = true;
};

struct PlatformSettings {
	bool enabled = false;
	/* Twitch : nom de la chaîne. Kick : slug de la chaîne.
	 * YouTube : vide = ton live en cours, sinon ID ou lien d'une vidéo en direct. */
	QString channel;
	/* Kick uniquement : ID de chatroom si la détection automatique échoue. */
	QString kickChatroomId;
};

/* Identifiants des applications développeur (une par plateforme).
 * Valeurs par défaut fixées à la compilation (options CMake), modifiables
 * dans les réglages avancés. */
struct AppCredentials {
	QString twitchClientId;
	QString youtubeClientId;
	QString youtubeClientSecret;
	QString kickClientId;
	QString kickClientSecret;
};

struct CompanionConfig {
	QMap<Platform, PlatformSettings> platforms;
	bool autoConnect = true;

	/* Repli Twitch sans application enregistrée : jeton collé à la main. */
	QString twitchManualLogin;
	QString twitchManualToken;

	AppCredentials apps;

	bool commandsEnabled = true;
	QList<ChatCommand> commands;

	/* Types d'alertes relayés vers les sources « Alertes ». */
	bool alertSubs = true;
	bool alertGifts = true;
	bool alertRaids = true;
	bool alertBits = true;
	bool alertFollows = true;
	bool alertTips = true;

	PlatformSettings platform(Platform p) const { return platforms.value(p); }
	static CompanionConfig defaults();
};

namespace CompanionConfigStore {
CompanionConfig load();
void save(const CompanionConfig &config);
QString filePath(const char *name);
} // namespace CompanionConfigStore

QString roleToKey(ChatRole role);
ChatRole roleFromKey(const QString &key);
