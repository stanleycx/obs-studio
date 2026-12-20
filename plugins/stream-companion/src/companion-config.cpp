#include "companion-config.hpp"
#include "build-credentials.h"

#include <obs-module.h>
#include <util/platform.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

ChatCommand makeCommand(const char *trigger, const char *response, ChatRole role, int cooldown)
{
	ChatCommand cmd;
	cmd.trigger = QString::fromUtf8(trigger);
	cmd.response = QString::fromUtf8(response);
	cmd.minRole = role;
	cmd.cooldownSeconds = cooldown;
	return cmd;
}

AppCredentials buildCredentials()
{
	AppCredentials apps;
	apps.twitchClientId = QStringLiteral(STREAM_COMPANION_TWITCH_CLIENT_ID);
	apps.youtubeClientId = QStringLiteral(STREAM_COMPANION_YOUTUBE_CLIENT_ID);
	apps.youtubeClientSecret = QStringLiteral(STREAM_COMPANION_YOUTUBE_CLIENT_SECRET);
	apps.kickClientId = QStringLiteral(STREAM_COMPANION_KICK_CLIENT_ID);
	apps.kickClientSecret = QStringLiteral(STREAM_COMPANION_KICK_CLIENT_SECRET);
	return apps;
}

QString valueOr(const QJsonObject &obj, const char *key, const QString &fallback)
{
	const QString value = obj.value(QLatin1String(key)).toString();
	return value.isEmpty() ? fallback : value;
}

} // namespace

QString CompanionConfigStore::filePath(const char *name)
{
	char *dir = obs_module_config_path("");
	os_mkdirs(dir);
	bfree(dir);

	char *path = obs_module_config_path(name);
	QString result = QString::fromUtf8(path);
	bfree(path);
	return result;
}

QString roleToKey(ChatRole role)
{
	switch (role) {
	case ChatRole::Subscriber:
		return QStringLiteral("subscriber");
	case ChatRole::Vip:
		return QStringLiteral("vip");
	case ChatRole::Moderator:
		return QStringLiteral("moderator");
	case ChatRole::Broadcaster:
		return QStringLiteral("broadcaster");
	case ChatRole::Everyone:
		break;
	}
	return QStringLiteral("everyone");
}

ChatRole roleFromKey(const QString &key)
{
	if (key == QLatin1String("subscriber")) {
		return ChatRole::Subscriber;
	}
	if (key == QLatin1String("vip")) {
		return ChatRole::Vip;
	}
	if (key == QLatin1String("moderator")) {
		return ChatRole::Moderator;
	}
	if (key == QLatin1String("broadcaster")) {
		return ChatRole::Broadcaster;
	}
	return ChatRole::Everyone;
}

CompanionConfig CompanionConfig::defaults()
{
	CompanionConfig config;
	config.apps = buildCredentials();
	for (Platform p : kAllPlatforms) {
		config.platforms.insert(p, PlatformSettings());
	}
	config.commands.append(makeCommand("!commandes", "Commandes disponibles : {commands}", ChatRole::Everyone, 30));
	config.commands.append(
		makeCommand("!uptime", "{channel} est en live depuis {uptime} ⏱️", ChatRole::Everyone, 30));
	config.commands.append(
		makeCommand("!discord", "Rejoins le Discord : https://discord.gg/ton-lien", ChatRole::Everyone, 30));
	config.commands.append(makeCommand("!so", "Allez voir {args} 💜", ChatRole::Moderator, 5));
	return config;
}

CompanionConfig CompanionConfigStore::load()
{
	QFile file(filePath("config.json"));
	if (!file.open(QIODevice::ReadOnly)) {
		return CompanionConfig::defaults();
	}

	const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
	CompanionConfig config;
	const AppCredentials builtIn = buildCredentials();

	const QJsonObject platforms = root.value("platforms").toObject();
	for (Platform p : kAllPlatforms) {
		const QJsonObject obj = platforms.value(platformKey(p)).toObject();
		PlatformSettings settings;
		settings.enabled = obj.value("enabled").toBool(false);
		settings.channel = obj.value("channel").toString();
		settings.kickChatroomId = obj.value("chatroom_id").toString();
		config.platforms.insert(p, settings);
	}

	/* Migration depuis la v1 (Twitch seul). */
	const QJsonObject legacyTwitch = root.value("twitch").toObject();
	if (!legacyTwitch.isEmpty() && !platforms.contains(QStringLiteral("twitch"))) {
		PlatformSettings twitch;
		twitch.channel = legacyTwitch.value("channel").toString();
		twitch.enabled = !twitch.channel.isEmpty();
		config.platforms.insert(Platform::Twitch, twitch);
		config.twitchManualLogin = legacyTwitch.value("login").toString();
		config.twitchManualToken = legacyTwitch.value("token").toString();
	}

	config.autoConnect = root.value("auto_connect").toBool(legacyTwitch.value("auto_connect").toBool(true));
	const QJsonObject manual = root.value("twitch_manual").toObject();
	if (!manual.isEmpty()) {
		config.twitchManualLogin = manual.value("login").toString();
		config.twitchManualToken = manual.value("token").toString();
	}

	const QJsonObject apps = root.value("apps").toObject();
	config.apps.twitchClientId = valueOr(apps, "twitch_client_id", builtIn.twitchClientId);
	config.apps.youtubeClientId = valueOr(apps, "youtube_client_id", builtIn.youtubeClientId);
	config.apps.youtubeClientSecret = valueOr(apps, "youtube_client_secret", builtIn.youtubeClientSecret);
	config.apps.kickClientId = valueOr(apps, "kick_client_id", builtIn.kickClientId);
	config.apps.kickClientSecret = valueOr(apps, "kick_client_secret", builtIn.kickClientSecret);

	config.commandsEnabled = root.value("commands_enabled").toBool(true);
	for (const QJsonValue &value : root.value("commands").toArray()) {
		const QJsonObject obj = value.toObject();
		ChatCommand cmd;
		cmd.trigger = obj.value("trigger").toString();
		cmd.response = obj.value("response").toString();
		cmd.minRole = roleFromKey(obj.value("role").toString());
		cmd.cooldownSeconds = obj.value("cooldown").toInt(10);
		cmd.enabled = obj.value("enabled").toBool(true);
		if (!cmd.trigger.isEmpty()) {
			config.commands.append(cmd);
		}
	}

	const QJsonObject alerts = root.value("alerts").toObject();
	config.alertSubs = alerts.value("subs").toBool(true);
	config.alertGifts = alerts.value("gifts").toBool(true);
	config.alertRaids = alerts.value("raids").toBool(true);
	config.alertBits = alerts.value("bits").toBool(true);
	config.alertFollows = alerts.value("follows").toBool(true);
	config.alertTips = alerts.value("tips").toBool(true);
	return config;
}

void CompanionConfigStore::save(const CompanionConfig &config)
{
	const AppCredentials builtIn = buildCredentials();

	QJsonObject platforms;
	for (Platform p : kAllPlatforms) {
		const PlatformSettings settings = config.platform(p);
		QJsonObject obj;
		obj["enabled"] = settings.enabled;
		obj["channel"] = settings.channel;
		if (p == Platform::Kick) {
			obj["chatroom_id"] = settings.kickChatroomId;
		}
		platforms[platformKey(p)] = obj;
	}

	QJsonObject manual;
	manual["login"] = config.twitchManualLogin;
	/* Jeton manuel stocké en clair (repli provisoire, cf. README). */
	manual["token"] = config.twitchManualToken;

	/* On n'écrit que les identifiants qui diffèrent de ceux compilés. */
	QJsonObject apps;
	auto putApp = [&apps](const char *key, const QString &value, const QString &builtInValue) {
		if (value != builtInValue) {
			apps[QLatin1String(key)] = value;
		}
	};
	putApp("twitch_client_id", config.apps.twitchClientId, builtIn.twitchClientId);
	putApp("youtube_client_id", config.apps.youtubeClientId, builtIn.youtubeClientId);
	putApp("youtube_client_secret", config.apps.youtubeClientSecret, builtIn.youtubeClientSecret);
	putApp("kick_client_id", config.apps.kickClientId, builtIn.kickClientId);
	putApp("kick_client_secret", config.apps.kickClientSecret, builtIn.kickClientSecret);

	QJsonArray commands;
	for (const ChatCommand &cmd : config.commands) {
		QJsonObject obj;
		obj["trigger"] = cmd.trigger;
		obj["response"] = cmd.response;
		obj["role"] = roleToKey(cmd.minRole);
		obj["cooldown"] = cmd.cooldownSeconds;
		obj["enabled"] = cmd.enabled;
		commands.append(obj);
	}

	QJsonObject alerts;
	alerts["subs"] = config.alertSubs;
	alerts["gifts"] = config.alertGifts;
	alerts["raids"] = config.alertRaids;
	alerts["bits"] = config.alertBits;
	alerts["follows"] = config.alertFollows;
	alerts["tips"] = config.alertTips;

	QJsonObject root;
	root["version"] = 2;
	root["platforms"] = platforms;
	root["auto_connect"] = config.autoConnect;
	root["twitch_manual"] = manual;
	root["apps"] = apps;
	root["commands_enabled"] = config.commandsEnabled;
	root["commands"] = commands;
	root["alerts"] = alerts;

	QSaveFile file(filePath("config.json"));
	if (!file.open(QIODevice::WriteOnly)) {
		blog(LOG_WARNING, "[stream-companion] Impossible d'écrire la configuration");
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.commit();
}
