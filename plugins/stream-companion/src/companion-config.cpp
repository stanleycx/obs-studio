#include "companion-config.hpp"

#include <obs-module.h>
#include <util/platform.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace {

QString configFilePath()
{
	char *path = obs_module_config_path("config.json");
	QString result = QString::fromUtf8(path);
	bfree(path);
	return result;
}

void ensureConfigDir()
{
	char *dir = obs_module_config_path("");
	os_mkdirs(dir);
	bfree(dir);
}

ChatCommand makeCommand(const char *trigger, const char *response, ChatRole role, int cooldown)
{
	ChatCommand cmd;
	cmd.trigger = QString::fromUtf8(trigger);
	cmd.response = QString::fromUtf8(response);
	cmd.minRole = role;
	cmd.cooldownSeconds = cooldown;
	return cmd;
}

} // namespace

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
	config.commands.append(makeCommand("!commandes", "Commandes disponibles : {commands}", ChatRole::Everyone, 30));
	config.commands.append(
		makeCommand("!uptime", "{channel} est en live depuis {uptime} ⏱️", ChatRole::Everyone, 30));
	config.commands.append(
		makeCommand("!discord", "Rejoins le Discord : https://discord.gg/ton-lien", ChatRole::Everyone, 30));
	config.commands.append(
		makeCommand("!so", "Allez voir {args} sur https://twitch.tv/{args} 💜", ChatRole::Moderator, 5));
	return config;
}

CompanionConfig CompanionConfigStore::load()
{
	QFile file(configFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return CompanionConfig::defaults();
	}

	const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
	CompanionConfig config;

	const QJsonObject twitch = root.value("twitch").toObject();
	config.twitchChannel = twitch.value("channel").toString();
	config.twitchLogin = twitch.value("login").toString();
	config.twitchToken = twitch.value("token").toString();
	config.autoConnect = twitch.value("auto_connect").toBool(true);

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
	return config;
}

void CompanionConfigStore::save(const CompanionConfig &config)
{
	QJsonObject twitch;
	twitch["channel"] = config.twitchChannel;
	twitch["login"] = config.twitchLogin;
	/* HYPOTHÈSE v1 : le jeton est stocké en clair dans le dossier de config
	 * du plugin. À remplacer par le trousseau du système (Keychain, etc.). */
	twitch["token"] = config.twitchToken;
	twitch["auto_connect"] = config.autoConnect;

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

	QJsonObject root;
	root["version"] = 1;
	root["twitch"] = twitch;
	root["commands_enabled"] = config.commandsEnabled;
	root["commands"] = commands;
	root["alerts"] = alerts;

	ensureConfigDir();
	QSaveFile file(configFilePath());
	if (!file.open(QIODevice::WriteOnly)) {
		blog(LOG_WARNING, "[stream-companion] Impossible d'écrire la configuration");
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.commit();
}
