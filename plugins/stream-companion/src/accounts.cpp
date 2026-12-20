#include "accounts.hpp"
#include "http-util.hpp"

#include <callback/calldata.h>
#include <callback/proc.h>
#include <obs-module.h>
#include <obs.h>

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

#include <atomic>

namespace {

std::atomic<AccountStore *> storeInstance{nullptr};

/* Port fixe : Kick exige une URL de redirection identique à celle déclarée
 * dans l'application. Google accepte n'importe quel port en loopback. */
constexpr quint16 kLoopbackPort = 38913;

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString randomUrlSafe(int bytes)
{
	QByteArray raw(bytes, Qt::Uninitialized);
	for (char &c : raw) {
		c = char(QRandomGenerator::system()->bounded(256));
	}
	return QString::fromLatin1(raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

QString pkceChallenge(const QString &verifier)
{
	const QByteArray hash = QCryptographicHash::hash(verifier.toLatin1(), QCryptographicHash::Sha256);
	return QString::fromLatin1(hash.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

void procGetAccount(void *, calldata_t *cd)
{
	/* Appelable depuis n'importe quel thread : account() et clientIdFor()
	 * copient sous mutex. */
	AccountStore *store = storeInstance.load();
	const char *key = calldata_string(cd, "platform");
	Platform platform = Platform::Twitch;
	if (!store || !key || !platformFromKey(QString::fromUtf8(key), &platform)) {
		calldata_set_bool(cd, "connected", false);
		return;
	}
	const Account account = store->account(platform);
	calldata_set_string(cd, "access_token", account.accessToken.toUtf8().constData());
	calldata_set_string(cd, "login", account.login.toUtf8().constData());
	calldata_set_string(cd, "user_id", account.userId.toUtf8().constData());
	calldata_set_string(cd, "client_id", store->clientIdFor(platform).toUtf8().constData());
	calldata_set_bool(cd, "connected", account.isValid());
}

} // namespace

AccountStore::AccountStore(QObject *parent) : QObject(parent), nam(new QNetworkAccessManager(this))
{
	storeInstance = this;
	load();

	/* Rafraîchit les jetons qui expirent bientôt (YouTube : 1 h). */
	refreshTimer.setInterval(60 * 1000);
	connect(&refreshTimer, &QTimer::timeout, this, [this]() {
		for (Platform p : kAllPlatforms) {
			refreshIfNeeded(p);
		}
	});
	refreshTimer.start();
}

AccountStore::~AccountStore()
{
	/* libobs ne permet pas de retirer un proc : le callback vérifie storeInstance. */
	storeInstance = nullptr;
	stopLoopback();
}

AccountStore *AccountStore::instance()
{
	return storeInstance.load();
}

QString AccountStore::clientIdFor(Platform platform) const
{
	std::lock_guard<std::mutex> lock(mutex);
	switch (platform) {
	case Platform::Twitch:
		return credentials.twitchClientId;
	case Platform::YouTube:
		return credentials.youtubeClientId;
	case Platform::Kick:
		return credentials.kickClientId;
	}
	return QString();
}

void AccountStore::setCredentials(const AppCredentials &newCredentials)
{
	std::lock_guard<std::mutex> lock(mutex);
	credentials = newCredentials;
}

bool AccountStore::hasApp(Platform platform) const
{
	std::lock_guard<std::mutex> lock(mutex);
	switch (platform) {
	case Platform::Twitch:
		return !credentials.twitchClientId.isEmpty();
	case Platform::YouTube:
		return !credentials.youtubeClientId.isEmpty();
	case Platform::Kick:
		return !credentials.kickClientId.isEmpty() && !credentials.kickClientSecret.isEmpty();
	}
	return false;
}

Account AccountStore::account(Platform platform) const
{
	std::lock_guard<std::mutex> lock(mutex);
	return accounts.value(platform);
}

QString AccountStore::scopesFor(Platform platform)
{
	switch (platform) {
	case Platform::Twitch:
		/* chat + clé de stream (multistream) + évènements (follows, subs, bits). */
		return QStringLiteral("chat:read chat:edit user:read:chat user:write:chat channel:read:stream_key "
				      "moderator:read:followers channel:read:subscriptions bits:read");
	case Platform::YouTube:
		return QStringLiteral("https://www.googleapis.com/auth/youtube.force-ssl "
				      "https://www.googleapis.com/auth/youtube.readonly");
	case Platform::Kick:
		return QStringLiteral("user:read channel:read chat:write events:subscribe streamkey:read");
	}
	return QString();
}

QString AccountStore::redirectUri()
{
	return QStringLiteral("http://localhost:%1/callback").arg(kLoopbackPort);
}

void AccountStore::login(Platform platform)
{
	cancelLogin();
	if (!hasApp(platform)) {
		emit loginFailed(platform, text("Accounts.NoApp"));
		return;
	}
	if (platform == Platform::Twitch) {
		loginTwitch();
	} else {
		loginWithBrowser(platform);
	}
}

void AccountStore::cancelLogin()
{
	++loginGeneration;
	stopLoopback();
	pendingState.clear();
	pendingVerifier.clear();
}

void AccountStore::logout(Platform platform)
{
	const Account old = account(platform);
	/* Révocation best-effort côté plateforme. */
	if (old.isValid()) {
		if (platform == Platform::Twitch) {
			QUrlQuery form;
			form.addQueryItem("client_id", clientIdFor(Platform::Twitch));
			form.addQueryItem("token", old.accessToken);
			Http::postForm(nam, QUrl("https://id.twitch.tv/oauth2/revoke"), form, {}, this,
				       [](int, const QJsonObject &, const QString &) {});
		} else if (platform == Platform::YouTube) {
			QUrlQuery form;
			form.addQueryItem("token", old.refreshToken.isEmpty() ? old.accessToken : old.refreshToken);
			Http::postForm(nam, QUrl("https://oauth2.googleapis.com/revoke"), form, {}, this,
				       [](int, const QJsonObject &, const QString &) {});
		}
	}
	setAccount(platform, Account());
}

/* --- Twitch : Device Code Flow (pas de secret ni de serveur local) ------- */

void AccountStore::loginTwitch()
{
	QString clientId;
	{
		std::lock_guard<std::mutex> lock(mutex);
		clientId = credentials.twitchClientId;
	}
	QUrlQuery form;
	form.addQueryItem("client_id", clientId);
	form.addQueryItem("scopes", scopesFor(Platform::Twitch));
	const quint64 generation = loginGeneration;

	Http::postForm(nam, QUrl("https://id.twitch.tv/oauth2/device"), form, {}, this,
		       [this, generation](int status, const QJsonObject &body, const QString &error) {
			       if (generation != loginGeneration) {
				       return;
			       }
			       if (status != 200) {
				       emit loginFailed(Platform::Twitch, error);
				       return;
			       }
			       const QString userCode = body.value("user_code").toString();
			       const QUrl url(body.value("verification_uri").toString());
			       const int interval = qMax(1, body.value("interval").toInt(5));
			       const QDateTime deadline =
				       QDateTime::currentDateTimeUtc().addSecs(body.value("expires_in").toInt(1800));
			       emit loginStatus(Platform::Twitch, text("Accounts.TwitchCode").arg(userCode));
			       QDesktopServices::openUrl(url);
			       pollTwitchDevice(body.value("device_code").toString(), interval, deadline);
		       });
}

void AccountStore::pollTwitchDevice(const QString &deviceCode, int intervalSeconds, const QDateTime &deadline)
{
	const quint64 generation = loginGeneration;
	QTimer::singleShot(intervalSeconds * 1000, this, [this, generation, deadline, deviceCode, intervalSeconds]() {
		if (generation != loginGeneration) {
			return;
		}
		if (QDateTime::currentDateTimeUtc() > deadline) {
			emit loginFailed(Platform::Twitch, text("Accounts.Expired"));
			return;
		}
		QString clientId;
		{
			std::lock_guard<std::mutex> lock(mutex);
			clientId = credentials.twitchClientId;
		}
		QUrlQuery form;
		form.addQueryItem("client_id", clientId);
		form.addQueryItem("scopes", scopesFor(Platform::Twitch));
		form.addQueryItem("device_code", deviceCode);
		form.addQueryItem("grant_type", "urn:ietf:params:oauth:grant-type:device_code");
		Http::postForm(nam, QUrl("https://id.twitch.tv/oauth2/token"), form, {}, this,
			       [this, generation, deadline, deviceCode,
				intervalSeconds](int status, const QJsonObject &body, const QString &error) {
				       if (generation != loginGeneration) {
					       return;
				       }
				       if (status == 200) {
					       storeTokens(Platform::Twitch, body, false);
					       return;
				       }
				       const QString message = body.value("message").toString();
				       if (message == QLatin1String("authorization_pending") ||
					   message == QLatin1String("slow_down")) {
					       pollTwitchDevice(deviceCode,
								message == QLatin1String("slow_down")
									? intervalSeconds + 5
									: intervalSeconds,
								deadline);
					       return;
				       }
				       emit loginFailed(Platform::Twitch, message.isEmpty() ? error : message);
			       });
	});
}

/* --- YouTube et Kick : code d'autorisation + PKCE + serveur loopback ----- */

void AccountStore::loginWithBrowser(Platform platform)
{
	stopLoopback();

	const QHostAddress addresses[] = {QHostAddress(QHostAddress::LocalHost),
					  QHostAddress(QHostAddress::LocalHostIPv6)};
	for (const QHostAddress &address : addresses) {
		auto *server = new QTcpServer(this);
		if (!server->listen(address, kLoopbackPort)) {
			delete server;
			continue;
		}
		connect(server, &QTcpServer::newConnection, this, [this, server]() {
			while (QTcpSocket *socket = server->nextPendingConnection()) {
				connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
					const QByteArray data = socket->peek(8192);
					if (!data.contains("\r\n\r\n")) {
						return;
					}
					handleRedirect(socket->readAll(), socket);
				});
				connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
			}
		});
		loopbackServers.append(server);
	}
	if (loopbackServers.isEmpty()) {
		emit loginFailed(platform, text("Accounts.PortBusy").arg(kLoopbackPort));
		return;
	}

	pendingPlatform = platform;
	pendingState = randomUrlSafe(24);
	pendingVerifier = randomUrlSafe(48);

	QUrl url;
	QUrlQuery query;
	if (platform == Platform::YouTube) {
		std::lock_guard<std::mutex> lock(mutex);
		url = QUrl("https://accounts.google.com/o/oauth2/v2/auth");
		query.addQueryItem("client_id", credentials.youtubeClientId);
		query.addQueryItem("access_type", "offline");
		query.addQueryItem("prompt", "consent");
	} else {
		std::lock_guard<std::mutex> lock(mutex);
		url = QUrl("https://id.kick.com/oauth/authorize");
		query.addQueryItem("client_id", credentials.kickClientId);
	}
	query.addQueryItem("response_type", "code");
	query.addQueryItem("redirect_uri", redirectUri());
	query.addQueryItem("scope", scopesFor(platform));
	query.addQueryItem("state", pendingState);
	query.addQueryItem("code_challenge", pkceChallenge(pendingVerifier));
	query.addQueryItem("code_challenge_method", "S256");
	url.setQuery(query);

	emit loginStatus(platform, text("Accounts.BrowserOpened"));
	QDesktopServices::openUrl(url);

	/* Abandon automatique après 5 minutes. */
	const quint64 generation = loginGeneration;
	QTimer::singleShot(5 * 60 * 1000, this, [this, generation, platform]() {
		if (generation != loginGeneration || loopbackServers.isEmpty()) {
			return;
		}
		cancelLogin();
		emit loginFailed(platform, text("Accounts.Expired"));
	});
}

void AccountStore::handleRedirect(const QByteArray &request, QObject *connection)
{
	auto *socket = qobject_cast<QTcpSocket *>(connection);
	const QByteArray firstLine = request.left(request.indexOf("\r\n"));
	const QList<QByteArray> parts = firstLine.split(' ');
	const QUrl url(QString::fromUtf8(parts.value(1)));
	const QUrlQuery query(url);

	const bool isCallback = url.path() == QLatin1String("/callback");
	const QString state = query.queryItemValue("state", QUrl::FullyDecoded);
	const QString code = query.queryItemValue("code", QUrl::FullyDecoded);
	const QString error = query.queryItemValue("error", QUrl::FullyDecoded);
	const bool ok = isCallback && !pendingState.isEmpty() && state == pendingState && !code.isEmpty();

	const QString title = ok ? text("Accounts.Page.Success") : text("Accounts.Page.Failure");
	const QByteArray html = QStringLiteral("<!doctype html><meta charset=utf-8><title>%1</title>"
					       "<body style=\"font-family:system-ui;background:#111318;color:#eee;"
					       "display:grid;place-items:center;height:100vh;margin:0\">"
					       "<div style=\"text-align:center\"><h2>%1</h2><p>%2</p></div>")
					.arg(title.toHtmlEscaped(), text("Accounts.Page.Close").toHtmlEscaped())
					.toUtf8();
	if (socket) {
		socket->write("HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nConnection: close\r\n"
			      "Content-Length: " +
			      QByteArray::number(html.size()) + "\r\n\r\n" + html);
		socket->disconnectFromHost();
	}

	if (!isCallback) {
		return;
	}

	const Platform platform = pendingPlatform;
	const QString verifier = pendingVerifier;
	stopLoopback();
	pendingState.clear();

	if (!ok) {
		emit loginFailed(platform, error.isEmpty() ? text("Accounts.Page.Failure") : error);
		return;
	}
	pendingVerifier = verifier;
	exchangeCode(platform, code);
}

void AccountStore::exchangeCode(Platform platform, const QString &code)
{
	QUrlQuery form;
	QUrl tokenUrl;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (platform == Platform::YouTube) {
			tokenUrl = QUrl("https://oauth2.googleapis.com/token");
			form.addQueryItem("client_id", credentials.youtubeClientId);
			form.addQueryItem("client_secret", credentials.youtubeClientSecret);
		} else {
			tokenUrl = QUrl("https://id.kick.com/oauth/token");
			form.addQueryItem("client_id", credentials.kickClientId);
			form.addQueryItem("client_secret", credentials.kickClientSecret);
		}
	}
	form.addQueryItem("code", code);
	form.addQueryItem("code_verifier", pendingVerifier);
	form.addQueryItem("grant_type", "authorization_code");
	form.addQueryItem("redirect_uri", redirectUri());
	pendingVerifier.clear();

	Http::postForm(nam, tokenUrl, form, {}, this,
		       [this, platform](int status, const QJsonObject &body, const QString &error) {
			       if (status != 200) {
				       emit loginFailed(platform, error);
				       return;
			       }
			       storeTokens(platform, body, false);
		       });
}

void AccountStore::stopLoopback()
{
	for (QTcpServer *server : loopbackServers) {
		server->close();
		server->deleteLater();
	}
	loopbackServers.clear();
}

/* --- Jetons et profil ---------------------------------------------------- */

void AccountStore::storeTokens(Platform platform, const QJsonObject &body, bool isRefresh)
{
	Account updated = account(platform);
	updated.accessToken = body.value("access_token").toString();
	const QString refresh = body.value("refresh_token").toString();
	if (!refresh.isEmpty()) {
		updated.refreshToken = refresh;
	}
	const int expiresIn = body.value("expires_in").toVariant().toInt();
	updated.expiresAt = expiresIn > 0 ? QDateTime::currentDateTimeUtc().addSecs(expiresIn) : QDateTime();
	/* Rafraîchissement silencieux ; à la connexion, on attend le profil
	 * pour prévenir le reste du plugin (un seul accountChanged). */
	setAccount(platform, updated, false);

	if (!isRefresh) {
		fetchProfile(platform);
	}
}

void AccountStore::fetchProfile(Platform platform)
{
	const Account current = account(platform);
	QUrl url;
	Http::Headers headers;
	if (platform == Platform::Twitch) {
		url = QUrl("https://id.twitch.tv/oauth2/validate");
		headers.append({"Authorization", "OAuth " + current.accessToken.toUtf8()});
	} else if (platform == Platform::YouTube) {
		url = QUrl("https://www.googleapis.com/youtube/v3/channels?part=snippet&mine=true");
		headers.append({"Authorization", Http::bearer(current.accessToken)});
	} else {
		url = QUrl("https://api.kick.com/public/v1/users");
		headers.append({"Authorization", Http::bearer(current.accessToken)});
	}

	Http::get(nam, url, headers, this, [this, platform](int status, const QJsonObject &body, const QString &error) {
		if (status != 200) {
			emit loginFailed(platform, error);
			return;
		}
		Account updated = account(platform);
		if (platform == Platform::Twitch) {
			updated.login = body.value("login").toString();
			updated.userId = body.value("user_id").toString();
			updated.displayName = updated.login;
		} else if (platform == Platform::YouTube) {
			const QJsonObject channel = body.value("items").toArray().first().toObject();
			updated.userId = channel.value("id").toString();
			updated.displayName = channel.value("snippet").toObject().value("title").toString();
			updated.login = updated.displayName;
		} else {
			const QJsonObject user = body.value("data").toArray().first().toObject();
			updated.userId = user.value("user_id").toVariant().toString();
			updated.displayName = user.value("name").toString();
			updated.login = updated.displayName.toLower();
		}
		setAccount(platform, updated);
		emit loginStatus(platform, text("Accounts.Connected").arg(updated.displayName));
	});
}

void AccountStore::refreshIfNeeded(Platform platform, bool force)
{
	const Account current = account(platform);
	if (!current.isValid() || current.refreshToken.isEmpty() || refreshing.value(platform)) {
		return;
	}
	if (!force &&
	    (!current.expiresAt.isValid() || QDateTime::currentDateTimeUtc().secsTo(current.expiresAt) > 10 * 60)) {
		return;
	}

	QUrl url;
	QUrlQuery form;
	{
		std::lock_guard<std::mutex> lock(mutex);
		if (platform == Platform::Twitch) {
			url = QUrl("https://id.twitch.tv/oauth2/token");
			form.addQueryItem("client_id", credentials.twitchClientId);
		} else if (platform == Platform::YouTube) {
			url = QUrl("https://oauth2.googleapis.com/token");
			form.addQueryItem("client_id", credentials.youtubeClientId);
			form.addQueryItem("client_secret", credentials.youtubeClientSecret);
		} else {
			url = QUrl("https://id.kick.com/oauth/token");
			form.addQueryItem("client_id", credentials.kickClientId);
			form.addQueryItem("client_secret", credentials.kickClientSecret);
		}
	}
	form.addQueryItem("grant_type", "refresh_token");
	form.addQueryItem("refresh_token", current.refreshToken);

	refreshing.insert(platform, true);
	Http::postForm(nam, url, form, {}, this,
		       [this, platform](int status, const QJsonObject &body, const QString &error) {
			       refreshing.insert(platform, false);
			       if (status == 200) {
				       storeTokens(platform, body, true);
				       return;
			       }
			       if (status == 400 || status == 401) {
				       /* Refresh refusé : il faut se reconnecter. */
				       setAccount(platform, Account());
				       emit loginFailed(platform, text("Accounts.SessionExpired"));
				       return;
			       }
			       blog(LOG_WARNING, "[stream-companion] Rafraîchissement %s échoué : %s",
				    platformKey(platform).toUtf8().constData(), error.toUtf8().constData());
		       });
}

void AccountStore::setAccount(Platform platform, const Account &updated, bool notify)
{
	{
		std::lock_guard<std::mutex> lock(mutex);
		accounts.insert(platform, updated);
	}
	save();
	if (notify) {
		emit accountChanged(platform);
	}
}

/* --- Persistance --------------------------------------------------------- */

void AccountStore::load()
{
	QFile file(CompanionConfigStore::filePath("accounts.json"));
	if (!file.open(QIODevice::ReadOnly)) {
		return;
	}
	const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
	std::lock_guard<std::mutex> lock(mutex);
	for (Platform p : kAllPlatforms) {
		const QJsonObject obj = root.value(platformKey(p)).toObject();
		if (obj.isEmpty()) {
			continue;
		}
		Account a;
		a.accessToken = obj.value("access_token").toString();
		a.refreshToken = obj.value("refresh_token").toString();
		a.expiresAt = QDateTime::fromString(obj.value("expires_at").toString(), Qt::ISODate);
		a.login = obj.value("login").toString();
		a.displayName = obj.value("display_name").toString();
		a.userId = obj.value("user_id").toString();
		accounts.insert(p, a);
	}
}

void AccountStore::save() const
{
	QJsonObject root;
	{
		std::lock_guard<std::mutex> lock(mutex);
		for (auto it = accounts.cbegin(); it != accounts.cend(); ++it) {
			if (!it.value().isValid()) {
				continue;
			}
			QJsonObject obj;
			obj["access_token"] = it.value().accessToken;
			obj["refresh_token"] = it.value().refreshToken;
			obj["expires_at"] = it.value().expiresAt.toString(Qt::ISODate);
			obj["login"] = it.value().login;
			obj["display_name"] = it.value().displayName;
			obj["user_id"] = it.value().userId;
			root[platformKey(it.key())] = obj;
		}
	}
	/* HYPOTHÈSE v2 : jetons en clair dans le dossier de config du plugin.
	 * À déplacer vers le trousseau du système (Keychain / Credential Manager). */
	QSaveFile file(CompanionConfigStore::filePath("accounts.json"));
	if (!file.open(QIODevice::WriteOnly)) {
		return;
	}
	file.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
	file.commit();
#ifndef _WIN32
	QFile::setPermissions(CompanionConfigStore::filePath("accounts.json"),
			      QFileDevice::ReadOwner | QFileDevice::WriteOwner);
#endif
}

/* --- Proc handler (accès des autres plugins) ---------------------------- */

void AccountStore::registerProcHandler()
{
	proc_handler_add(obs_get_proc_handler(),
			 "void stream_companion_get_account(in string platform, out string access_token, "
			 "out string login, out string user_id, out string client_id, out bool connected)",
			 procGetAccount, nullptr);
}
