#include "account-bridge.hpp"

#include <obs-module.h>
#include <obs.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUrlQuery>

namespace {
constexpr const char *kAccountProc = "stream_companion_get_account";

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString calldataString(calldata_t *cd, const char *name)
{
	const char *value = nullptr;
	calldata_get_string(cd, name, &value);
	return QString::fromUtf8(value ? value : "");
}
} // namespace

LinkedAccount queryLinkedAccount(Platform platform)
{
	LinkedAccount account;
	const char *id = platformInfo(platform).accountId;
	if (!id || !*id) {
		return account;
	}

	proc_handler_t *ph = obs_get_proc_handler();
	calldata_t cd;
	calldata_init(&cd);
	calldata_set_string(&cd, "platform", id);
	account.bridgeAvailable = proc_handler_call(ph, kAccountProc, &cd);
	if (account.bridgeAvailable) {
		account.connected = calldata_bool(&cd, "connected");
		account.accessToken = calldataString(&cd, "access_token");
		account.login = calldataString(&cd, "login");
		account.userId = calldataString(&cd, "user_id");
		account.clientId = calldataString(&cd, "client_id");
	}
	calldata_free(&cd);
	return account;
}

StreamKeyFetcher::StreamKeyFetcher(QObject *parent) : QObject(parent) {}

bool StreamKeyFetcher::supports(Platform platform)
{
	return platform == Platform::Twitch || platform == Platform::YouTube || platform == Platform::Kick;
}

void StreamKeyFetcher::fetch(Platform platform)
{
	const LinkedAccount account = queryLinkedAccount(platform);
	if (!account.bridgeAvailable) {
		emit failed(text("Multistream.Account.NoBridge"));
		return;
	}
	if (!account.connected || account.accessToken.isEmpty()) {
		emit failed(text("Multistream.Account.NotConnected"));
		return;
	}

	QNetworkRequest request;
	request.setRawHeader("Authorization", "Bearer " + account.accessToken.toUtf8());
	request.setRawHeader("Accept", "application/json");

	switch (platform) {
	case Platform::Twitch: {
		/* https://dev.twitch.tv/docs/api/reference/#get-stream-key (scope channel:read:stream_key) */
		QUrl url("https://api.twitch.tv/helix/streams/key");
		QUrlQuery query;
		query.addQueryItem("broadcaster_id", account.userId);
		url.setQuery(query);
		request.setUrl(url);
		request.setRawHeader("Client-Id", account.clientId.toUtf8());
		break;
	}
	case Platform::YouTube: {
		/* https://developers.google.com/youtube/v3/live/docs/liveStreams/list (scope youtube.readonly) */
		request.setUrl(QUrl("https://www.googleapis.com/youtube/v3/liveStreams?part=cdn,snippet&mine=true"));
		break;
	}
	case Platform::Kick: {
		/* Hypothèse : GET /public/v1/channels renvoie l'URL et la clé avec le scope streamkey:read. */
		request.setUrl(QUrl("https://api.kick.com/public/v1/channels"));
		break;
	}
	default:
		emit failed(text("Multistream.Account.Unsupported"));
		return;
	}

	QNetworkReply *reply = network.get(request);
	connect(reply, &QNetworkReply::finished, this, [this, reply, platform]() {
		reply->deleteLater();
		const QByteArray body = reply->readAll();
		if (reply->error() != QNetworkReply::NoError) {
			blog(LOG_WARNING, "[multistream] Récupération de la clé échouée (%d) : %s", (int)reply->error(),
			     body.left(300).constData());
			emit failed(text("Multistream.Account.RequestFailed"));
			return;
		}

		const QJsonObject root = QJsonDocument::fromJson(body).object();
		QString server;
		QString key;

		if (platform == Platform::Twitch) {
			const QJsonArray data = root.value("data").toArray();
			key = data.isEmpty() ? QString() : data.first().toObject().value("stream_key").toString();
			server = QStringLiteral("auto");
		} else if (platform == Platform::YouTube) {
			/* On préfère le flux par défaut du compte, sinon le premier. */
			QJsonObject chosen;
			for (const QJsonValue &item : root.value("items").toArray()) {
				const QJsonObject obj = item.toObject();
				if (chosen.isEmpty() ||
				    obj.value("snippet").toObject().value("isDefaultStream").toBool()) {
					chosen = obj;
				}
			}
			const QJsonObject ingest = chosen.value("cdn").toObject().value("ingestionInfo").toObject();
			key = ingest.value("streamName").toString();
			server = ingest.value("rtmpsIngestionAddress").toString();
			if (server.isEmpty()) {
				server = ingest.value("ingestionAddress").toString();
			}
		} else if (platform == Platform::Kick) {
			const QJsonArray data = root.value("data").toArray();
			const QJsonObject channel = data.isEmpty() ? QJsonObject() : data.first().toObject();
			const QJsonObject stream = channel.value("stream").toObject();
			server = stream.value("url").toString(channel.value("stream_url").toString());
			key = stream.value("key").toString(channel.value("stream_key").toString());
		}

		if (key.isEmpty() || server.isEmpty()) {
			emit failed(text("Multistream.Account.NoKey"));
			return;
		}
		emit fetched(server, key);
	});
}
