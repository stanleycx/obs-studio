#include "youtube-chat-client.hpp"
#include "accounts.hpp"
#include "http-util.hpp"

#include <obs-module.h>

#include <QJsonArray>
#include <QRegularExpression>
#include <QUrlQuery>

namespace {

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Accepte un ID de vidéo ou un lien youtube.com/watch?v=, youtu.be/, /live/. */
QString extractVideoId(const QString &input)
{
	const QString trimmed = input.trimmed();
	if (trimmed.isEmpty()) {
		return QString();
	}
	static const QRegularExpression re(QStringLiteral("(?:v=|youtu\\.be/|/live/|/shorts/)([A-Za-z0-9_-]{11})"));
	const QRegularExpressionMatch match = re.match(trimmed);
	if (match.hasMatch()) {
		return match.captured(1);
	}
	return trimmed;
}

} // namespace

YouTubeChatClient::YouTubeChatClient(QObject *parent) : ChatPlatformClient(parent)
{
	pollTimer.setSingleShot(true);
	connect(&pollTimer, &QTimer::timeout, this, [this]() {
		if (liveChatId.isEmpty()) {
			findLiveChat();
		} else {
			poll();
		}
	});
}

QString YouTubeChatClient::token() const
{
	AccountStore *store = AccountStore::instance();
	return store ? store->account(Platform::YouTube).accessToken : QString();
}

void YouTubeChatClient::start(const QString &videoOrUrl)
{
	stop();
	if (token().isEmpty()) {
		setState(State::Disconnected, text("Chat.Status.LoginRequired").arg(QStringLiteral("YouTube")));
		return;
	}
	ownChannelId = AccountStore::instance()->account(Platform::YouTube).userId;
	videoId = extractVideoId(videoOrUrl);
	label = QStringLiteral("YouTube");
	running = true;
	setState(State::Connecting);
	findLiveChat();
}

void YouTubeChatClient::stop()
{
	running = false;
	++generation;
	pollTimer.stop();
	liveChatId.clear();
	pageToken.clear();
	firstPage = true;
	setState(State::Disconnected);
}

void YouTubeChatClient::retryLater(const QString &detail, int seconds)
{
	setState(State::Connecting, detail);
	pollTimer.start(seconds * 1000);
}

void YouTubeChatClient::findLiveChat()
{
	AccountStore *store = AccountStore::instance();
	if (!running || !store) {
		return;
	}

	QUrl url;
	if (!videoId.isEmpty()) {
		url = QUrl("https://www.googleapis.com/youtube/v3/videos");
		QUrlQuery q;
		q.addQueryItem("part", "liveStreamingDetails,snippet");
		q.addQueryItem("id", videoId);
		url.setQuery(q);
	} else {
		url = QUrl("https://www.googleapis.com/youtube/v3/liveBroadcasts");
		QUrlQuery q;
		q.addQueryItem("part", "snippet");
		q.addQueryItem("broadcastStatus", "active");
		q.addQueryItem("broadcastType", "all");
		url.setQuery(q);
	}

	const quint64 gen = generation;
	Http::get(store->network(), url, {{"Authorization", Http::bearer(token())}}, this,
		  [this, gen](int status, const QJsonObject &body, const QString &error) {
			  if (gen != generation || !running) {
				  return;
			  }
			  if (status == 401 && !retriedAuth) {
				  retriedAuth = true;
				  AccountStore::instance()->refreshIfNeeded(Platform::YouTube, true);
				  retryLater(QString(), 5);
				  return;
			  }
			  if (status != 200) {
				  retryLater(error, 60);
				  return;
			  }
			  retriedAuth = false;
			  const QJsonObject item = body.value("items").toArray().first().toObject();
			  const QString chatId =
				  videoId.isEmpty() ? item.value("snippet").toObject().value("liveChatId").toString()
						    : item.value("liveStreamingDetails")
							      .toObject()
							      .value("activeLiveChatId")
							      .toString();
			  if (chatId.isEmpty()) {
				  /* Pas encore en live : on revérifie chaque minute (1 unité de quota). */
				  retryLater(text("Chat.Status.YouTubeNoLive"), 60);
				  return;
			  }
			  const QString title = item.value("snippet").toObject().value("title").toString();
			  if (!title.isEmpty()) {
				  label = title;
			  }
			  liveChatId = chatId;
			  firstPage = true;
			  pageToken.clear();
			  setState(State::Connected);
			  poll();
		  });
}

void YouTubeChatClient::poll()
{
	AccountStore *store = AccountStore::instance();
	if (!running || !store || liveChatId.isEmpty()) {
		return;
	}

	QUrl url("https://www.googleapis.com/youtube/v3/liveChat/messages");
	QUrlQuery q;
	q.addQueryItem("liveChatId", liveChatId);
	q.addQueryItem("part", "snippet,authorDetails");
	q.addQueryItem("maxResults", "200");
	if (!pageToken.isEmpty()) {
		q.addQueryItem("pageToken", pageToken);
	}
	url.setQuery(q);

	const quint64 gen = generation;
	Http::get(store->network(), url, {{"Authorization", Http::bearer(token())}}, this,
		  [this, gen](int status, const QJsonObject &body, const QString &error) {
			  if (gen != generation || !running) {
				  return;
			  }
			  if (status == 401 && !retriedAuth) {
				  retriedAuth = true;
				  AccountStore::instance()->refreshIfNeeded(Platform::YouTube, true);
				  pollTimer.start(5000);
				  return;
			  }
			  if (status == 403 || status == 404) {
				  /* Chat terminé/désactivé ou quota épuisé. */
				  liveChatId.clear();
				  retryLater(error, 120);
				  return;
			  }
			  if (status != 200) {
				  pollTimer.start(15000);
				  return;
			  }
			  retriedAuth = false;
			  if (!body.value("offlineAt").toString().isEmpty()) {
				  liveChatId.clear();
				  retryLater(text("Chat.Status.YouTubeEnded"), 60);
				  return;
			  }

			  for (const QJsonValue &value : body.value("items").toArray()) {
				  handleItem(value.toObject(), firstPage);
			  }
			  firstPage = false;
			  pageToken = body.value("nextPageToken").toString();

			  /* On respecte le délai demandé par YouTube, avec un minimum de
			   * 5 s pour ménager le quota. */
			  const int interval = qMax(5000, body.value("pollingIntervalMillis").toInt(5000));
			  pollTimer.start(interval);
		  });
}

void YouTubeChatClient::handleItem(const QJsonObject &item, bool initial)
{
	const QJsonObject snippet = item.value("snippet").toObject();
	const QJsonObject author = item.value("authorDetails").toObject();
	const QString type = snippet.value("type").toString();

	ChatMessage msg;
	msg.platform = Platform::YouTube;
	msg.login = author.value("channelId").toString();
	msg.displayName = author.value("displayName").toString();
	msg.text = snippet.value("displayMessage").toString();
	if (author.value("isChatOwner").toBool()) {
		msg.role = ChatRole::Broadcaster;
	} else if (author.value("isChatModerator").toBool()) {
		msg.role = ChatRole::Moderator;
	} else if (author.value("isChatSponsor").toBool()) {
		msg.role = ChatRole::Subscriber;
	}

	/* Nos propres messages reviennent dans le flux : déjà affichés localement. */
	if (msg.login == ownChannelId && consumeEcho(msg.text)) {
		return;
	}

	StreamAlert alert;
	alert.platform = Platform::YouTube;
	alert.user = msg.displayName;
	bool hasAlert = true;

	if (type == QLatin1String("textMessageEvent")) {
		hasAlert = false;
	} else if (type == QLatin1String("superChatEvent")) {
		const QJsonObject details = snippet.value("superChatDetails").toObject();
		alert.type = AlertType::Tip;
		alert.detail = details.value("amountDisplayString").toString();
		alert.message = details.value("userComment").toString();
	} else if (type == QLatin1String("superStickerEvent")) {
		alert.type = AlertType::Tip;
		alert.detail = snippet.value("superStickerDetails").toObject().value("amountDisplayString").toString();
	} else if (type == QLatin1String("newSponsorEvent")) {
		alert.type = AlertType::Subscription;
	} else if (type == QLatin1String("memberMilestoneChatEvent")) {
		const QJsonObject details = snippet.value("memberMilestoneChatDetails").toObject();
		alert.type = AlertType::Subscription;
		alert.detail = text("Alert.Detail.Months").arg(details.value("memberMonth").toInt());
		alert.message = details.value("userComment").toString();
	} else if (type == QLatin1String("membershipGiftingEvent")) {
		alert.type = AlertType::GiftSub;
		alert.detail = text("Alert.Detail.GiftCount")
				       .arg(snippet.value("membershipGiftingDetails")
						    .toObject()
						    .value("giftMembershipsCount")
						    .toInt());
	} else if (type == QLatin1String("chatEndedEvent")) {
		liveChatId.clear();
		retryLater(text("Chat.Status.YouTubeEnded"), 60);
		return;
	} else {
		/* giftMembershipReceivedEvent, pollEvent, suppressions… ignorés. */
		return;
	}

	if (!msg.text.isEmpty()) {
		msg.isHistory = initial;
		emit messageReceived(msg);
	}
	if (hasAlert && !initial) {
		emit alertReceived(alert);
	}
}

bool YouTubeChatClient::canSend() const
{
	return state() == State::Connected && !liveChatId.isEmpty() && !token().isEmpty();
}

bool YouTubeChatClient::sendMessage(const QString &message)
{
	AccountStore *store = AccountStore::instance();
	const QString clean = message.simplified().left(200); /* limite YouTube : 200 caractères */
	if (!canSend() || clean.isEmpty() || !store) {
		return false;
	}

	QJsonObject details;
	details["messageText"] = clean;
	QJsonObject snippet;
	snippet["liveChatId"] = liveChatId;
	snippet["type"] = QStringLiteral("textMessageEvent");
	snippet["textMessageDetails"] = details;
	QJsonObject body;
	body["snippet"] = snippet;

	rememberSent(clean);
	Http::postJson(store->network(), QUrl("https://www.googleapis.com/youtube/v3/liveChat/messages?part=snippet"),
		       body, {{"Authorization", Http::bearer(token())}}, this,
		       [this](int status, const QJsonObject &, const QString &error) {
			       if (status != 200) {
				       ChatMessage note;
				       note.platform = Platform::YouTube;
				       note.isSystem = true;
				       note.text = text("Chat.SendFailed").arg(error);
				       emit messageReceived(note);
			       }
		       });
	return true;
}
