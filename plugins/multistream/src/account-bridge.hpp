#pragma once

#include "platforms.hpp"

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

/*
 * Pont vers les comptes connectés dans le plugin stream-companion.
 * stream-companion expose le proc global libobs :
 *   stream_companion_get_account(in string platform, out string access_token,
 *     out string login, out string user_id, out string client_id, out bool connected)
 * Si le proc n'existe pas (plugin absent ou ancienne version), on reste en
 * saisie manuelle de l'URL et de la clé.
 */
struct LinkedAccount {
	bool bridgeAvailable = false;
	bool connected = false;
	QString accessToken;
	QString login;
	QString userId;
	QString clientId;
};

LinkedAccount queryLinkedAccount(Platform platform);

/* Récupère l'URL de serveur et la clé de stream d'un compte connecté. */
class StreamKeyFetcher : public QObject {
	Q_OBJECT

public:
	explicit StreamKeyFetcher(QObject *parent = nullptr);

	static bool supports(Platform platform);
	void fetch(Platform platform);

signals:
	void fetched(const QString &server, const QString &key);
	void failed(const QString &message);

private:
	QNetworkAccessManager network;
};
