#include "multistream-config.hpp"

#include <obs-module.h>
#include <util/bmem.h>
#include <util/platform.h>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

QString Destination::displayName() const
{
	if (!label.trimmed().isEmpty()) {
		return label.trimmed();
	}
	return QString::fromUtf8(platformInfo(platform).displayName);
}

bool Destination::isComplete() const
{
	return !server.trimmed().isEmpty() && !key.trimmed().isEmpty();
}

bool Destination::sameConnection(const Destination &other) const
{
	return platform == other.platform && server == other.server && key == other.key;
}

namespace {
QString configFilePath()
{
	char *dir = obs_module_config_path("");
	if (dir) {
		os_mkdirs(dir);
		bfree(dir);
	}
	char *path = obs_module_config_path("multistream.json");
	QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}
} // namespace

namespace MultistreamConfigStore {

MultistreamConfig load()
{
	MultistreamConfig config;
	QFile file(configFilePath());
	if (!file.open(QIODevice::ReadOnly)) {
		return config;
	}

	const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
	config.enabled = root.value("enabled").toBool(false);
	for (const QJsonValue &value : root.value("destinations").toArray()) {
		const QJsonObject obj = value.toObject();
		Destination dest;
		dest.uid = obj.value("uid").toString();
		if (dest.uid.isEmpty()) {
			dest.uid = QUuid::createUuid().toString(QUuid::WithoutBraces);
		}
		dest.platform = platformFromId(obj.value("platform").toString());
		dest.label = obj.value("label").toString();
		dest.server = obj.value("server").toString();
		dest.key = obj.value("key").toString();
		dest.enabled = obj.value("enabled").toBool(true);
		config.destinations.append(dest);
	}
	return config;
}

void save(const MultistreamConfig &config)
{
	QJsonArray destinations;
	for (const Destination &dest : config.destinations) {
		QJsonObject obj;
		obj["uid"] = dest.uid;
		obj["platform"] = QString::fromUtf8(platformInfo(dest.platform).id);
		obj["label"] = dest.label;
		obj["server"] = dest.server;
		obj["key"] = dest.key;
		obj["enabled"] = dest.enabled;
		destinations.append(obj);
	}

	QJsonObject root;
	root["enabled"] = config.enabled;
	root["destinations"] = destinations;

	QSaveFile file(configFilePath());
	if (!file.open(QIODevice::WriteOnly)) {
		blog(LOG_WARNING, "[multistream] Impossible d'écrire la configuration");
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.commit();
}

} // namespace MultistreamConfigStore
