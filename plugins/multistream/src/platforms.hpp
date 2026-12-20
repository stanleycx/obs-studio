#pragma once

#include <QColor>
#include <QList>
#include <QPair>
#include <QString>

/* Plateformes prises en charge par le multistream. L'ordre sert à l'affichage. */
enum class Platform {
	YouTube,
	Twitch,
	Kick,
	TikTok,
	Custom,
};

struct PlatformInfo {
	Platform platform;
	/* Identifiant stable, utilisé dans le fichier de config. */
	const char *id;
	const char *displayName;
	QColor color;
	/* Service OBS utilisé : "rtmp_common" (liste de serveurs d'OBS) ou "rtmp_custom". */
	const char *serviceId;
	/* Nom du service dans rtmp-services/data/services.json (rtmp_common seulement). */
	const char *commonServiceName;
	/* Serveurs proposés (libellé, URL). Vide = l'URL doit être collée par l'utilisateur. */
	QList<QPair<QString, QString>> servers;
	/* Exemple d'URL affiché quand l'utilisateur doit la saisir lui-même. */
	const char *serverPlaceholder;
	/* Page où l'utilisateur trouve sa clé de stream. */
	const char *keyPageUrl;
	/* Identifiant attendu par le proc "stream_companion_get_account", vide si non géré. */
	const char *accountId;
};

const QList<PlatformInfo> &allPlatforms();
const PlatformInfo &platformInfo(Platform platform);
Platform platformFromId(const QString &id);
