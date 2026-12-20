#include "platforms.hpp"

/*
 * Hypothèses (à valider) :
 * - YouTube et Twitch passent par le service "rtmp_common" d'OBS, qui connaît déjà
 *   leurs serveurs (Twitch en "auto" choisit le serveur d'ingest le plus proche).
 * - Kick et TikTok donnent une URL de serveur propre à chaque compte (et, pour TikTok,
 *   souvent propre à chaque live) : l'utilisateur la colle avec la clé.
 */
const QList<PlatformInfo> &allPlatforms()
{
	static const QList<PlatformInfo> platforms = {
		{Platform::YouTube,
		 "youtube",
		 "YouTube",
		 QColor(0xFF, 0x00, 0x33),
		 "rtmp_common",
		 "YouTube - RTMPS",
		 {{QStringLiteral("Principal (RTMPS)"), QStringLiteral("rtmps://a.rtmps.youtube.com:443/live2")},
		  {QStringLiteral("Secours (RTMPS)"), QStringLiteral("rtmps://b.rtmps.youtube.com:443/live2?backup=1")}},
		 "",
		 "https://studio.youtube.com/channel/UC/livestreaming",
		 "youtube"},
		{Platform::Twitch,
		 "twitch",
		 "Twitch",
		 QColor(0x91, 0x46, 0xFF),
		 "rtmp_common",
		 "Twitch",
		 {{QStringLiteral("Automatique (le plus proche)"), QStringLiteral("auto")}},
		 "",
		 "https://dashboard.twitch.tv/settings/stream",
		 "twitch"},
		{Platform::Kick,
		 "kick",
		 "Kick",
		 QColor(0x53, 0xFC, 0x18),
		 "rtmp_custom",
		 "",
		 {},
		 "rtmps://xxxxxxxx.global-contribute.live-video.net/app",
		 "https://dashboard.kick.com/settings/stream",
		 "kick"},
		{Platform::TikTok,
		 "tiktok",
		 "TikTok",
		 QColor(0xFE, 0x2C, 0x55),
		 "rtmp_custom",
		 "",
		 {},
		 "rtmp://push-rtmp-xx.tiktokcdn.com/game/",
		 "https://livecenter.tiktok.com/producer",
		 ""},
		{Platform::Custom,
		 "custom",
		 "RTMP personnalisé",
		 QColor(0x8A, 0x8F, 0x98),
		 "rtmp_custom",
		 "",
		 {},
		 "rtmp://serveur/app",
		 "",
		 ""},
	};
	return platforms;
}

const PlatformInfo &platformInfo(Platform platform)
{
	for (const PlatformInfo &info : allPlatforms()) {
		if (info.platform == platform) {
			return info;
		}
	}
	return allPlatforms().back();
}

Platform platformFromId(const QString &id)
{
	for (const PlatformInfo &info : allPlatforms()) {
		if (id == QLatin1String(info.id)) {
			return info.platform;
		}
	}
	return Platform::Custom;
}
