#include "kick-chat-client.hpp"
#include "accounts.hpp"
#include "http-util.hpp"
#include "websocket-client.hpp"

#include <obs-module.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace {

/* Clé publique de l'app Pusher de kick.com (cluster us2). À surveiller :
 * Kick peut la changer sans prévenir. */
constexpr const char *kPusherUrl =
	"wss://ws-us2.pusher.com/app/32cbd69e4b950bf97679?protocol=7&client=js&version=8.4.0&flash=false";

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* "[emote:37226:KEKW]" -> "KEKW" */
QString stripEmotes(QString content)
{
	static const QRegularExpression re(QStringLiteral("\\[emote:\\d+:([^\\]]+)\\]"));
	return content.replace(re, QStringLiteral("\\1"));
}

QJsonObject parseData(const QJsonValue &value)
{
	/* Pusher encode « data » en chaîne JSON. */
	if (value.isString()) {
		return QJsonDocument::fromJson(value.toString().toUtf8()).object();
	}
	return value.toObject();
}

} // namespace

KickChatClient::KickChatClient(QObject *parent) : ChatPlatformClient(parent)
{
	/* Pusher coupe après 120 s d'inactivité. */
	pingTimer.setInterval(60 * 1000);
	connect(&pingTimer, &QTimer::timeout, this, [this]() {
		if (ws && ws->isOpen()) {
			ws->sendText(QStringLiteral("{\"event\":\"pusher:ping\",\"data\":{}}"));
		}
	});
	reconnectTimer.setSingleShot(true);
	connect(&reconnectTimer, &QTimer::timeout, this, [this]() {
		if (chatroomId.isEmpty()) {
			lookupChannel();
		} else {
			openPusher();
		}
	});
}

void KickChatClient::start(const QString &channelSlug, const QString &manualChatroomId)
{
	stop();
	AccountStore *store = AccountStore::instance();
	const Account account = store ? store->account(Platform::Kick) : Account();

	slug = channelSlug.trimmed().toLower();
	if (slug.isEmpty()) {
		slug = account.login;
	}
	if (slug.isEmpty()) {
		setState(State::Disconnected, text("Chat.Status.NoChannel"));
		return;
	}
	chatroomId = manualChatroomId.trimmed();
	label = slug;
	running = true;
	attempts = 0;
	/* Pour envoyer sur sa propre chaîne. Corrigé par lookupChannel(). */
	if (slug == account.login) {
		broadcasterUserId = account.userId;
	}
	setState(State::Connecting);

	if (chatroomId.isEmpty()) {
		lookupChannel();
	} else {
		openPusher();
	}
}

void KickChatClient::stop()
{
	running = false;
	++generation;
	pingTimer.stop();
	reconnectTimer.stop();
	if (ws) {
		ws->disconnect(this);
		ws->close();
		ws->deleteLater();
		ws = nullptr;
	}
	channelId.clear();
	broadcasterUserId.clear();
	setState(State::Disconnected);
}

void KickChatClient::scheduleReconnect(const QString &detail)
{
	if (!running) {
		return;
	}
	setState(State::Connecting, detail);
	const int delay = qMin(60, 2 << qMin(attempts, 5));
	++attempts;
	reconnectTimer.start(delay * 1000);
}

/* L'ID de chatroom n'est pas exposé par l'API officielle : on passe par
 * l'API du site (peut être bloquée par Cloudflare -> saisie manuelle). */
void KickChatClient::lookupChannel()
{
	AccountStore *store = AccountStore::instance();
	if (!running || !store) {
		return;
	}
	const quint64 gen = generation;
	Http::get(store->network(), QUrl(QStringLiteral("https://kick.com/api/v2/channels/%1").arg(slug)),
		  {{"Accept", "application/json"}}, this,
		  [this, gen](int status, const QJsonObject &body, const QString &) {
			  if (gen != generation || !running) {
				  return;
			  }
			  if (status != 200) {
				  running = false;
				  setState(State::Disconnected, text("Chat.Status.KickLookupFailed"));
				  return;
			  }
			  chatroomId = body.value("chatroom").toObject().value("id").toVariant().toString();
			  channelId = body.value("id").toVariant().toString();
			  const QString userId = body.value("user_id").toVariant().toString();
			  if (!userId.isEmpty()) {
				  broadcasterUserId = userId;
			  }
			  if (chatroomId.isEmpty()) {
				  running = false;
				  setState(State::Disconnected, text("Chat.Status.KickLookupFailed"));
				  return;
			  }
			  openPusher();
		  });
}

void KickChatClient::openPusher()
{
	if (!running) {
		return;
	}
	if (!ws) {
		ws = new WebSocketClient(this);
		connect(ws, &WebSocketClient::textMessageReceived, this, &KickChatClient::onPusherMessage);
		connect(ws, &WebSocketClient::disconnected, this, [this]() {
			pingTimer.stop();
			scheduleReconnect(QString());
		});
		connect(ws, &WebSocketClient::errorOccurred, this,
			[this](const QString &error) { scheduleReconnect(error); });
	}
	ws->open(QUrl(QString::fromLatin1(kPusherUrl)));
}

void KickChatClient::onPusherMessage(const QString &raw)
{
	const QJsonObject root = QJsonDocument::fromJson(raw.toUtf8()).object();
	const QString event = root.value("event").toString();
	const QJsonObject data = parseData(root.value("data"));

	if (event == QLatin1String("pusher:connection_established")) {
		auto subscribe = [this](const QString &channel) {
			QJsonObject payload;
			payload["auth"] = QString();
			payload["channel"] = channel;
			QJsonObject message;
			message["event"] = QStringLiteral("pusher:subscribe");
			message["data"] = payload;
			ws->sendText(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
		};
		subscribe(QStringLiteral("chatrooms.%1.v2").arg(chatroomId));
		if (!channelId.isEmpty()) {
			subscribe(QStringLiteral("channel.%1").arg(channelId));
		}
		pingTimer.start();
		return;
	}
	if (event == QLatin1String("pusher_internal:subscription_succeeded")) {
		attempts = 0;
		setState(State::Connected, canSend() ? QString() : text("Chat.Status.ReadOnly"));
		return;
	}
	if (event == QLatin1String("pusher:ping")) {
		ws->sendText(QStringLiteral("{\"event\":\"pusher:pong\",\"data\":{}}"));
		return;
	}

	StreamAlert alert;
	alert.platform = Platform::Kick;

	if (event == QLatin1String("App\\Events\\ChatMessageEvent")) {
		const QJsonObject sender = data.value("sender").toObject();
		const QJsonObject identity = sender.value("identity").toObject();
		ChatMessage msg;
		msg.platform = Platform::Kick;
		msg.login = sender.value("slug").toString();
		msg.displayName = sender.value("username").toString();
		msg.color = QColor(identity.value("color").toString());
		msg.text = stripEmotes(data.value("content").toString());
		for (const QJsonValue &badge : identity.value("badges").toArray()) {
			const QString type = badge.toObject().value("type").toString();
			msg.badges.append(type);
			if (type == QLatin1String("broadcaster")) {
				msg.role = ChatRole::Broadcaster;
			} else if (type == QLatin1String("moderator") && msg.role < ChatRole::Moderator) {
				msg.role = ChatRole::Moderator;
			} else if (type == QLatin1String("vip") && msg.role < ChatRole::Vip) {
				msg.role = ChatRole::Vip;
			} else if ((type == QLatin1String("subscriber") || type == QLatin1String("founder")) &&
				   msg.role < ChatRole::Subscriber) {
				msg.role = ChatRole::Subscriber;
			}
		}
		AccountStore *store = AccountStore::instance();
		if (store && msg.login == store->account(Platform::Kick).login && consumeEcho(msg.text)) {
			return;
		}
		emit messageReceived(msg);
		return;
	}

	/* Noms d'évènements observés sur le Pusher de kick.com (non documentés). */
	if (event == QLatin1String("App\\Events\\SubscriptionEvent")) {
		alert.type = AlertType::Subscription;
		alert.user = data.value("username").toString();
		const int months = data.value("months").toInt();
		if (months > 1) {
			alert.detail = text("Alert.Detail.Months").arg(months);
		}
	} else if (event == QLatin1String("App\\Events\\GiftedSubscriptionsEvent")) {
		alert.type = AlertType::GiftSub;
		alert.user = data.value("gifter_username").toString();
		alert.detail = text("Alert.Detail.GiftCount")
				       .arg(qMax(1, int(data.value("gifted_usernames").toArray().size())));
	} else if (event == QLatin1String("App\\Events\\StreamHostEvent")) {
		alert.type = AlertType::Raid;
		alert.user = data.value("host_username").toString();
		alert.detail = text("Alert.Detail.Viewers").arg(data.value("number_viewers").toInt());
		alert.message = data.value("optional_message").toString();
	} else if (event == QLatin1String("App\\Events\\FollowersUpdated")) {
		if (!data.value("followed").toBool() || data.value("username").toString().isEmpty()) {
			return;
		}
		alert.type = AlertType::Follow;
		alert.user = data.value("username").toString();
	} else {
		return;
	}
	if (alert.user.isEmpty()) {
		alert.user = text("Alert.Anonymous");
	}
	emit alertReceived(alert);
}

bool KickChatClient::canSend() const
{
	AccountStore *store = AccountStore::instance();
	return state() == State::Connected && store && store->isConnected(Platform::Kick) &&
	       !broadcasterUserId.isEmpty();
}

bool KickChatClient::sendMessage(const QString &message)
{
	AccountStore *store = AccountStore::instance();
	const QString clean = message.simplified().left(500);
	if (!canSend() || clean.isEmpty()) {
		return false;
	}

	QJsonObject body;
	body["type"] = QStringLiteral("user");
	body["content"] = clean;
	body["broadcaster_user_id"] = broadcasterUserId.toLongLong();

	rememberSent(clean);
	Http::postJson(store->network(), QUrl("https://api.kick.com/public/v1/chat"), body,
		       {{"Authorization", Http::bearer(store->account(Platform::Kick).accessToken)}}, this,
		       [this](int status, const QJsonObject &, const QString &error) {
			       if (status != 200) {
				       ChatMessage note;
				       note.platform = Platform::Kick;
				       note.isSystem = true;
				       note.text = text("Chat.SendFailed").arg(error);
				       emit messageReceived(note);
			       }
		       });
	return true;
}
