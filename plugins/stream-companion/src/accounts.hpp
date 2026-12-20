#pragma once

#include "companion-config.hpp"
#include "companion-types.hpp"

#include <QDateTime>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QTimer>
#include <QUrl>

#include <mutex>

class QNetworkAccessManager;
class QTcpServer;

struct Account {
	QString accessToken;
	QString refreshToken;
	QDateTime expiresAt; /* invalide = n'expire pas / inconnu */
	QString login;       /* identifiant technique (pseudo Twitch, slug Kick…) */
	QString displayName;
	QString userId; /* user_id Twitch/Kick, ID de chaîne YouTube */
	bool isValid() const { return !accessToken.isEmpty(); }
};

/* Magasin de comptes : connexion OAuth à chaque plateforme, stockage et
 * rafraîchissement des jetons. Exposé aux autres plugins (ex. multistream)
 * via le proc handler global de libobs :
 *
 *   stream_companion_get_account(in string platform, out string access_token,
 *       out string login, out string user_id, out string client_id, out bool connected)
 *
 * platform = "twitch" | "youtube" | "kick". */
class AccountStore : public QObject {
	Q_OBJECT

public:
	explicit AccountStore(QObject *parent = nullptr);
	~AccountStore() override;

	static AccountStore *instance();

	void setCredentials(const AppCredentials &credentials);
	bool hasApp(Platform platform) const;
	QString clientIdFor(Platform platform) const;

	Account account(Platform platform) const;
	bool isConnected(Platform platform) const { return account(platform).isValid(); }

	void login(Platform platform);
	void cancelLogin();
	void logout(Platform platform);
	void refreshIfNeeded(Platform platform, bool force = false);

	QNetworkAccessManager *network() const { return nam; }

	void registerProcHandler();

	static QString scopesFor(Platform platform);
	static QString redirectUri();

signals:
	void accountChanged(Platform platform);
	void loginStatus(Platform platform, const QString &message);
	void loginFailed(Platform platform, const QString &error);

private:
	void loginTwitch();
	void pollTwitchDevice(const QString &deviceCode, int intervalSeconds, const QDateTime &deadline);
	void loginWithBrowser(Platform platform);
	void handleRedirect(const QByteArray &request, QObject *connection);
	void exchangeCode(Platform platform, const QString &code);
	void storeTokens(Platform platform, const QJsonObject &body, bool isRefresh);
	void fetchProfile(Platform platform);
	void setAccount(Platform platform, const Account &account, bool notify = true);
	void stopLoopback();

	void load();
	void save() const;

	QNetworkAccessManager *nam = nullptr;
	QTimer refreshTimer;

	mutable std::mutex mutex; /* protège accounts et credentials (proc handler multi-thread) */
	QMap<Platform, Account> accounts;
	AppCredentials credentials;

	/* Connexion par navigateur en cours (YouTube, Kick). */
	QList<QTcpServer *> loopbackServers;
	Platform pendingPlatform = Platform::Twitch;
	QString pendingState;
	QString pendingVerifier;
	quint64 loginGeneration = 0;
	QMap<Platform, bool> refreshing;
};
