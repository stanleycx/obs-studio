#include "twitch-chat-client.hpp"
#include "accounts.hpp"
#include "http-util.hpp"
#include "websocket-client.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <obs-module.h>

#include <QRandomGenerator>
#include <QRegularExpression>

namespace {
constexpr const char *kTwitchHost = "irc.chat.twitch.tv";
constexpr quint16 kTwitchTlsPort = 6697;
constexpr quint16 kTwitchPlainPort = 6667;

QString unescapeTagValue(const QString &value)
{
	QString out;
	out.reserve(value.size());
	for (qsizetype i = 0; i < value.size(); ++i) {
		const QChar c = value.at(i);
		if (c != QLatin1Char('\\') || i + 1 >= value.size()) {
			out.append(c);
			continue;
		}
		const QChar next = value.at(++i);
		if (next == QLatin1Char('s')) {
			out.append(QLatin1Char(' '));
		} else if (next == QLatin1Char(':')) {
			out.append(QLatin1Char(';'));
		} else if (next == QLatin1Char('r')) {
			out.append(QLatin1Char('\r'));
		} else if (next == QLatin1Char('n')) {
			out.append(QLatin1Char('\n'));
		} else {
			out.append(next);
		}
	}
	return out;
}
} // namespace

TwitchChatClient::TwitchChatClient(QObject *parent) : ChatPlatformClient(parent)
{
	/* Twitch envoie un PING toutes les ~5 min ; on en envoie un aussi pour
	 * détecter plus vite une connexion morte. */
	pingTimer.setInterval(4 * 60 * 1000);
	connect(&pingTimer, &QTimer::timeout, this, [this]() { sendRaw(QStringLiteral("PING :tmi.twitch.tv")); });

	reconnectTimer.setSingleShot(true);
	connect(&reconnectTimer, &QTimer::timeout, this, &TwitchChatClient::openSocket);

	/* EventSub : si aucun message (même keepalive) n'arrive à temps, on
	 * reconnecte. */
	eventSubWatchdog.setSingleShot(true);
	connect(&eventSubWatchdog, &QTimer::timeout, this, [this]() {
		if (wantConnected && !currentUserId.isEmpty()) {
			startEventSub(QUrl("wss://eventsub.wss.twitch.tv/ws"));
		}
	});
}

TwitchChatClient::~TwitchChatClient()
{
	wantConnected = false;
	if (socket) {
		socket->abort();
	}
}

void TwitchChatClient::start(const QString &channel, const QString &login, const QString &token, const QString &userId,
			     const QString &clientId)
{
	stop();

	currentChannel = channel.trimmed().toLower();
	if (currentChannel.startsWith(QLatin1Char('#'))) {
		currentChannel.remove(0, 1);
	}
	currentLogin = login.trimmed().toLower();
	currentToken = token.trimmed();
	if (currentToken.startsWith(QLatin1String("oauth:"))) {
		currentToken.remove(0, 6);
	}

	if (currentChannel.isEmpty()) {
		setState(State::Disconnected, QString::fromUtf8(obs_module_text("Chat.Status.NoChannel")));
		return;
	}

	anonymous = currentLogin.isEmpty() || currentToken.isEmpty();
	label = QStringLiteral("#") + currentChannel;
	wantConnected = true;
	reconnectAttempts = 0;
	openSocket();

	/* Follows : seulement sur sa propre chaîne (Twitch exige broadcaster ou modo). */
	currentUserId = (!anonymous && currentLogin == currentChannel) ? userId : QString();
	currentClientId = clientId;
	if (!currentUserId.isEmpty() && !currentClientId.isEmpty()) {
		startEventSub(QUrl("wss://eventsub.wss.twitch.tv/ws"));
	}
}

void TwitchChatClient::stop()
{
	wantConnected = false;
	eventSubWatchdog.stop();
	if (eventSub) {
		eventSub->disconnect(this);
		eventSub->close();
		eventSub->deleteLater();
		eventSub = nullptr;
	}
	reconnectTimer.stop();
	pingTimer.stop();
	if (socket) {
		if (socket->state() == QAbstractSocket::ConnectedState) {
			sendRaw(QStringLiteral("QUIT"));
		}
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
		socket = nullptr;
	}
	buffer.clear();
	setState(State::Disconnected);
}

void TwitchChatClient::openSocket()
{
	if (!wantConnected) {
		return;
	}

	if (socket) {
		socket->disconnect(this);
		socket->abort();
		socket->deleteLater();
	}

	socket = new QSslSocket(this);
	connect(socket, &QSslSocket::encrypted, this, &TwitchChatClient::onConnected);
	connect(socket, &QSslSocket::readyRead, this, &TwitchChatClient::onReadyRead);
	connect(socket, &QSslSocket::disconnected, this, &TwitchChatClient::onDisconnected);
	connect(socket, &QSslSocket::errorOccurred, this, &TwitchChatClient::onSocketError);

	setState(State::Connecting);

	if (QSslSocket::supportsSsl()) {
		socket->connectToHostEncrypted(QString::fromLatin1(kTwitchHost), kTwitchTlsPort);
		return;
	}

	/* Pas de backend TLS disponible dans ce build de Qt : on ne transmet
	 * jamais le jeton en clair, donc lecture seule anonyme sur le port 6667. */
	blog(LOG_WARNING, "[stream-companion] TLS indisponible, connexion anonyme en clair");
	anonymous = true;
	connect(socket, &QSslSocket::connected, this, &TwitchChatClient::onConnected);
	socket->connectToHost(QString::fromLatin1(kTwitchHost), kTwitchPlainPort);
}

void TwitchChatClient::onConnected()
{
	reconnectAttempts = 0;
	sendRaw(QStringLiteral("CAP REQ :twitch.tv/tags twitch.tv/commands"));
	if (anonymous) {
		const quint32 suffix = QRandomGenerator::global()->bounded(10000u, 99999u);
		sendRaw(QStringLiteral("NICK justinfan%1").arg(suffix));
	} else {
		sendRaw(QStringLiteral("PASS oauth:%1").arg(currentToken));
		sendRaw(QStringLiteral("NICK %1").arg(currentLogin));
	}
	sendRaw(QStringLiteral("JOIN #%1").arg(currentChannel));
	pingTimer.start();
}

void TwitchChatClient::onReadyRead()
{
	buffer.append(socket->readAll());
	qsizetype pos = 0;
	while ((pos = buffer.indexOf("\r\n")) >= 0) {
		const QString line = QString::fromUtf8(buffer.left(pos));
		buffer.remove(0, pos + 2);
		if (!line.isEmpty()) {
			handleLine(line);
		}
	}
}

void TwitchChatClient::onSocketError()
{
	if (!socket) {
		return;
	}
	blog(LOG_WARNING, "[stream-companion] Erreur socket Twitch : %s", socket->errorString().toUtf8().constData());
	setState(State::Disconnected, socket->errorString());
	scheduleReconnect();
}

void TwitchChatClient::onDisconnected()
{
	pingTimer.stop();
	setState(State::Disconnected);
	scheduleReconnect();
}

void TwitchChatClient::scheduleReconnect()
{
	if (!wantConnected || reconnectTimer.isActive()) {
		return;
	}
	/* Backoff exponentiel plafonné à 60 s. */
	const int delay = qMin(60, 1 << qMin(reconnectAttempts, 6));
	++reconnectAttempts;
	reconnectTimer.start(delay * 1000);
}

bool TwitchChatClient::canSend() const
{
	return state() == State::Connected && !anonymous;
}

bool TwitchChatClient::sendMessage(const QString &text)
{
	QString clean = text;
	clean.replace(QLatin1Char('\r'), QLatin1Char(' ')).replace(QLatin1Char('\n'), QLatin1Char(' '));
	clean = clean.trimmed();
	if (!canSend() || clean.isEmpty()) {
		return false;
	}
	/* Limite Twitch : 500 caractères par message. */
	if (clean.size() > 500) {
		clean.truncate(500);
	}
	sendRaw(QStringLiteral("PRIVMSG #%1 :%2").arg(currentChannel, clean));
	rememberSent(clean);
	return true;
}

void TwitchChatClient::sendRaw(const QString &line)
{
	if (!socket || socket->state() != QAbstractSocket::ConnectedState) {
		return;
	}
	socket->write(line.toUtf8() + "\r\n");
}

QHash<QString, QString> TwitchChatClient::parseTags(const QString &raw)
{
	QHash<QString, QString> tags;
	const QStringList parts = raw.split(QLatin1Char(';'));
	for (const QString &part : parts) {
		const qsizetype eq = part.indexOf(QLatin1Char('='));
		if (eq < 0) {
			tags.insert(part, QString());
		} else {
			tags.insert(part.left(eq), unescapeTagValue(part.mid(eq + 1)));
		}
	}
	return tags;
}

ChatRole TwitchChatClient::roleFromBadges(const QString &badges)
{
	if (badges.contains(QLatin1String("broadcaster/"))) {
		return ChatRole::Broadcaster;
	}
	if (badges.contains(QLatin1String("moderator/"))) {
		return ChatRole::Moderator;
	}
	if (badges.contains(QLatin1String("vip/"))) {
		return ChatRole::Vip;
	}
	if (badges.contains(QLatin1String("subscriber/")) || badges.contains(QLatin1String("founder/"))) {
		return ChatRole::Subscriber;
	}
	return ChatRole::Everyone;
}

/* Format : [@tags] [:prefix] COMMAND [params...] [:trailing] */
void TwitchChatClient::handleLine(const QString &line)
{
	QString rest = line;
	QHash<QString, QString> tags;
	QString prefix;

	if (rest.startsWith(QLatin1Char('@'))) {
		const qsizetype sp = rest.indexOf(QLatin1Char(' '));
		tags = parseTags(rest.mid(1, sp - 1));
		rest = rest.mid(sp + 1);
	}
	if (rest.startsWith(QLatin1Char(':'))) {
		const qsizetype sp = rest.indexOf(QLatin1Char(' '));
		prefix = rest.mid(1, sp - 1);
		rest = rest.mid(sp + 1);
	}

	QString trailing;
	const qsizetype trailingPos = rest.indexOf(QLatin1String(" :"));
	if (trailingPos >= 0) {
		trailing = rest.mid(trailingPos + 2);
		rest = rest.left(trailingPos);
	} else if (rest.startsWith(QLatin1Char(':'))) {
		trailing = rest.mid(1);
		rest.clear();
	}
	const QStringList params = rest.split(QLatin1Char(' '), Qt::SkipEmptyParts);
	if (params.isEmpty()) {
		return;
	}
	const QString &command = params.first();

	if (command == QLatin1String("PING")) {
		sendRaw(QStringLiteral("PONG :%1").arg(trailing));
		return;
	}

	if (command == QLatin1String("RECONNECT")) {
		/* Twitch demande de se reconnecter (maintenance serveur). */
		if (socket) {
			socket->disconnectFromHost();
		}
		return;
	}

	if (command == QLatin1String("ROOMSTATE") || command == QLatin1String("366")) {
		setState(State::Connected,
			 anonymous ? QString::fromUtf8(obs_module_text("Chat.Status.ReadOnly")) : QString());
		return;
	}

	if (command == QLatin1String("NOTICE")) {
		if (trailing.contains(QLatin1String("Login authentication failed")) ||
		    trailing.contains(QLatin1String("Improperly formatted auth"))) {
			wantConnected = false;
			setState(State::Disconnected, QString::fromUtf8(obs_module_text("Chat.Status.AuthFailed")));
			if (socket) {
				socket->disconnectFromHost();
			}
			return;
		}
		ChatMessage msg;
		msg.platform = Platform::Twitch;
		msg.isSystem = true;
		msg.text = trailing;
		emit messageReceived(msg);
		return;
	}

	if (command == QLatin1String("PRIVMSG")) {
		ChatMessage msg;
		msg.platform = Platform::Twitch;
		msg.login = prefix.section(QLatin1Char('!'), 0, 0);
		msg.displayName = tags.value(QStringLiteral("display-name"));
		if (msg.displayName.isEmpty()) {
			msg.displayName = msg.login;
		}
		msg.color = QColor(tags.value(QStringLiteral("color")));
		const QString badges = tags.value(QStringLiteral("badges"));
		msg.badges = badges.split(QLatin1Char(','), Qt::SkipEmptyParts);
		msg.role = roleFromBadges(badges);
		msg.text = trailing;

		static const QString actionPrefix = QStringLiteral("\x01"
								   "ACTION ");
		if (msg.text.startsWith(actionPrefix)) {
			msg.isAction = true;
			msg.text = msg.text.mid(actionPrefix.size());
			if (msg.text.endsWith(QChar(0x01))) {
				msg.text.chop(1);
			}
		}
		emit messageReceived(msg);

		const int bits = tags.value(QStringLiteral("bits")).toInt();
		if (bits > 0) {
			StreamAlert alert;
			alert.platform = Platform::Twitch;
			alert.type = AlertType::Bits;
			alert.user = msg.displayName;
			alert.detail = QStringLiteral("%1 bits").arg(bits);
			alert.message = msg.text;
			emit alertReceived(alert);
		}
		return;
	}

	if (command == QLatin1String("USERNOTICE")) {
		const QString msgId = tags.value(QStringLiteral("msg-id"));
		StreamAlert alert;
		alert.platform = Platform::Twitch;
		alert.user = tags.value(QStringLiteral("display-name"));
		alert.message = trailing;

		if (msgId == QLatin1String("sub") || msgId == QLatin1String("resub")) {
			alert.type = AlertType::Subscription;
			const int months = tags.value(QStringLiteral("msg-param-cumulative-months")).toInt();
			if (months > 1) {
				alert.detail = QString::fromUtf8(obs_module_text("Alert.Detail.Months")).arg(months);
			}
		} else if (msgId == QLatin1String("subgift") || msgId == QLatin1String("anonsubgift")) {
			/* Les subs d'un don groupé (submysterygift) arrivent aussi un par un :
			 * on ne garde que l'alerte groupée. */
			if (tags.contains(QStringLiteral("msg-param-community-gift-id"))) {
				return;
			}
			alert.type = AlertType::GiftSub;
			alert.detail = QString::fromUtf8(obs_module_text("Alert.Detail.GiftTo"))
					       .arg(tags.value(QStringLiteral("msg-param-recipient-display-name")));
		} else if (msgId == QLatin1String("submysterygift")) {
			alert.type = AlertType::GiftSub;
			alert.detail = QString::fromUtf8(obs_module_text("Alert.Detail.GiftCount"))
					       .arg(tags.value(QStringLiteral("msg-param-mass-gift-count")).toInt());
		} else if (msgId == QLatin1String("raid")) {
			alert.type = AlertType::Raid;
			alert.user = tags.value(QStringLiteral("msg-param-displayName"), alert.user);
			alert.detail = QString::fromUtf8(obs_module_text("Alert.Detail.Viewers"))
					       .arg(tags.value(QStringLiteral("msg-param-viewerCount")).toInt());
		} else {
			return;
		}

		if (alert.user.isEmpty()) {
			alert.user = QString::fromUtf8(obs_module_text("Alert.Anonymous"));
		}

		ChatMessage sys;
		sys.platform = Platform::Twitch;
		sys.isSystem = true;
		sys.text = tags.value(QStringLiteral("system-msg"));
		if (!sys.text.isEmpty()) {
			emit messageReceived(sys);
		}

		emit alertReceived(alert);
	}
}

/* --- EventSub (follows) -------------------------------------------------- */

void TwitchChatClient::startEventSub(const QUrl &url)
{
	if (!eventSub) {
		eventSub = new WebSocketClient(this);
		connect(eventSub, &WebSocketClient::textMessageReceived, this, &TwitchChatClient::onEventSubMessage);
		connect(eventSub, &WebSocketClient::errorOccurred, this, [](const QString &error) {
			blog(LOG_WARNING, "[stream-companion] EventSub Twitch : %s", error.toUtf8().constData());
		});
	}
	eventSub->open(url);
	/* Sans session_welcome sous 30 s, on retente. */
	eventSubWatchdog.start(30 * 1000);
}

void TwitchChatClient::onEventSubMessage(const QString &text)
{
	const QJsonObject root = QJsonDocument::fromJson(text.toUtf8()).object();
	const QString type = root.value("metadata").toObject().value("message_type").toString();
	const QJsonObject payload = root.value("payload").toObject();

	eventSubWatchdog.start((eventSubKeepalive + 10) * 1000);

	if (type == QLatin1String("session_welcome")) {
		const QJsonObject session = payload.value("session").toObject();
		eventSubKeepalive = qMax(10, session.value("keepalive_timeout_seconds").toInt(30));
		eventSubWatchdog.start((eventSubKeepalive + 10) * 1000);
		subscribeFollows(session.value("id").toString());
	} else if (type == QLatin1String("session_reconnect")) {
		/* Twitch migre la session : les abonnements suivent automatiquement. */
		const QString reconnectUrl = payload.value("session").toObject().value("reconnect_url").toString();
		if (!reconnectUrl.isEmpty()) {
			startEventSub(QUrl(reconnectUrl));
		}
	} else if (type == QLatin1String("notification")) {
		const QString subType = payload.value("subscription").toObject().value("type").toString();
		const QJsonObject event = payload.value("event").toObject();
		if (subType == QLatin1String("channel.follow")) {
			StreamAlert alert;
			alert.platform = Platform::Twitch;
			alert.type = AlertType::Follow;
			alert.user = event.value("user_name").toString();
			emit alertReceived(alert);
		}
	}
}

void TwitchChatClient::subscribeFollows(const QString &sessionId)
{
	AccountStore *store = AccountStore::instance();
	if (!store || sessionId.isEmpty()) {
		return;
	}

	QJsonObject condition;
	condition["broadcaster_user_id"] = currentUserId;
	condition["moderator_user_id"] = currentUserId;
	QJsonObject transport;
	transport["method"] = QStringLiteral("websocket");
	transport["session_id"] = sessionId;
	QJsonObject body;
	body["type"] = QStringLiteral("channel.follow");
	body["version"] = QStringLiteral("2");
	body["condition"] = condition;
	body["transport"] = transport;

	const Http::Headers headers = {{"Authorization", Http::bearer(currentToken)},
				       {"Client-Id", currentClientId.toUtf8()}};
	Http::postJson(store->network(), QUrl("https://api.twitch.tv/helix/eventsub/subscriptions"), body, headers,
		       this, [](int status, const QJsonObject &, const QString &error) {
			       if (status != 202) {
				       blog(LOG_WARNING,
					    "[stream-companion] Abonnement follows Twitch refusé (%d) : %s", status,
					    error.toUtf8().constData());
			       }
		       });
}
