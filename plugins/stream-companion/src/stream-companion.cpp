#include "stream-companion.hpp"
#include "alert-renderer.hpp"
#include "alerts-source.hpp"
#include "chat-dock.hpp"
#include "kick-chat-client.hpp"
#include "settings-dialog.hpp"
#include "twitch-chat-client.hpp"
#include "youtube-chat-client.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QMainWindow>
#include <QPointer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("stream-companion", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Chat multi-plateformes, commandes de chat et alertes de stream intégrés";
}

namespace {
QPointer<StreamCompanion> companionInstance;
constexpr const char *kDockId = "stream-companion-chat";

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

void frontendEvent(enum obs_frontend_event event, void *)
{
	if (!companionInstance) {
		return;
	}
	switch (event) {
	case OBS_FRONTEND_EVENT_STREAMING_STARTED:
		companionInstance->onStreamingStarted();
		break;
	case OBS_FRONTEND_EVENT_STREAMING_STOPPED:
		companionInstance->onStreamingStopped();
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		companionInstance->shutdown();
		break;
	default:
		break;
	}
}
} // namespace

/* --- StreamCompanion ---------------------------------------------------- */

StreamCompanion::StreamCompanion(QObject *parent) : QObject(parent)
{
	qRegisterMetaType<ChatMessage>("ChatMessage");
	qRegisterMetaType<StreamAlert>("StreamAlert");
	qRegisterMetaType<Platform>("Platform");

	currentConfig = CompanionConfigStore::load();

	accountStore = new AccountStore(this);
	accountStore->setCredentials(currentConfig.apps);
	accountStore->registerProcHandler();

	twitch = new TwitchChatClient(this);
	youtube = new YouTubeChatClient(this);
	kick = new KickChatClient(this);

	for (Platform p : kAllPlatforms) {
		ChatPlatformClient *c = client(p);
		connect(c, &ChatPlatformClient::messageReceived, this, &StreamCompanion::onIncomingMessage);
		connect(c, &ChatPlatformClient::alertReceived, this, &StreamCompanion::onIncomingAlert);
		connect(c, &ChatPlatformClient::stateChanged, this, &StreamCompanion::platformStateChanged);
	}

	/* Connexion/déconnexion d'un compte : on relance la plateforme concernée. */
	connect(accountStore, &AccountStore::accountChanged, this, [this](Platform p) {
		if (currentConfig.platform(p).enabled) {
			connectPlatform(p);
		}
	});
	connect(accountStore, &AccountStore::loginStatus, this,
		[this](Platform p, const QString &message) { systemNote(message, p); });
	connect(accountStore, &AccountStore::loginFailed, this, [this](Platform p, const QString &error) {
		systemNote(text("Accounts.Failed").arg(platformName(p), error), p);
	});

	commands.setCommands(currentConfig.commands, currentConfig.commandsEnabled);
	if (obs_frontend_streaming_active()) {
		onStreamingStarted();
	}
}

StreamCompanion *StreamCompanion::instance()
{
	return companionInstance;
}

ChatPlatformClient *StreamCompanion::client(Platform platform) const
{
	switch (platform) {
	case Platform::Twitch:
		return twitch;
	case Platform::YouTube:
		return youtube;
	case Platform::Kick:
		return kick;
	}
	return twitch;
}

QList<ChatPlatformClient *> StreamCompanion::enabledClients() const
{
	QList<ChatPlatformClient *> list;
	for (Platform p : kAllPlatforms) {
		if (currentConfig.platform(p).enabled) {
			list.append(client(p));
		}
	}
	return list;
}

bool StreamCompanion::anyActive() const
{
	for (Platform p : kAllPlatforms) {
		if (client(p)->state() != ChatPlatformClient::State::Disconnected) {
			return true;
		}
	}
	return false;
}

void StreamCompanion::applyConfig(const CompanionConfig &config)
{
	const CompanionConfig previous = currentConfig;
	currentConfig = config;
	CompanionConfigStore::save(currentConfig);
	accountStore->setCredentials(currentConfig.apps);
	commands.setCommands(currentConfig.commands, currentConfig.commandsEnabled);

	/* On ne relance que les plateformes dont les réglages ont changé. */
	for (Platform p : kAllPlatforms) {
		const PlatformSettings before = previous.platform(p);
		const PlatformSettings after = currentConfig.platform(p);
		const bool manualChanged = p == Platform::Twitch &&
					   (previous.twitchManualLogin != currentConfig.twitchManualLogin ||
					    previous.twitchManualToken != currentConfig.twitchManualToken);
		if (!after.enabled) {
			client(p)->stop();
		} else if (!before.enabled || before.channel != after.channel ||
			   before.kickChatroomId != after.kickChatroomId || manualChanged ||
			   client(p)->state() == ChatPlatformClient::State::Disconnected) {
			connectPlatform(p);
		}
	}
	emit configChanged();
}

void StreamCompanion::connectAll()
{
	for (Platform p : kAllPlatforms) {
		if (currentConfig.platform(p).enabled) {
			connectPlatform(p);
		}
	}
}

void StreamCompanion::disconnectAll()
{
	for (Platform p : kAllPlatforms) {
		client(p)->stop();
	}
}

void StreamCompanion::connectPlatform(Platform platform)
{
	const PlatformSettings settings = currentConfig.platform(platform);
	const Account account = accountStore->account(platform);

	switch (platform) {
	case Platform::Twitch: {
		QString channel = settings.channel;
		QString login = account.login;
		QString token = account.accessToken;
		if (!account.isValid()) {
			/* Repli : jeton collé à la main, ou lecture seule anonyme. */
			login = currentConfig.twitchManualLogin;
			token = currentConfig.twitchManualToken;
		}
		if (channel.isEmpty()) {
			channel = login;
		}
		twitch->start(channel, login, token, account.isValid() ? account.userId : QString(),
			      accountStore->clientIdFor(Platform::Twitch));
		break;
	}
	case Platform::YouTube:
		youtube->start(settings.channel);
		break;
	case Platform::Kick:
		kick->start(settings.channel, settings.kickChatroomId);
		break;
	}
}

QList<Platform> StreamCompanion::postToChat(const QString &message, const QList<Platform> &targets)
{
	QList<Platform> sent;
	for (Platform p : targets) {
		if (client(p)->sendMessage(message)) {
			sent.append(p);
		}
	}
	return sent;
}

void StreamCompanion::sendChatMessage(const QString &message, std::optional<Platform> target)
{
	QList<Platform> targets;
	if (target) {
		targets.append(*target);
	} else {
		for (ChatPlatformClient *c : enabledClients()) {
			targets.append(c->platform());
		}
	}

	const QList<Platform> sent = postToChat(message, targets);
	if (sent.isEmpty()) {
		systemNote(text("Chat.NothingSent"));
		return;
	}

	/* Les plateformes ne renvoient pas (ou on filtre) nos propres messages :
	 * on les affiche localement, une seule ligne. */
	ChatMessage self;
	self.platform = sent.first();
	self.allPlatforms = sent.size() > 1;
	const Account account = accountStore->account(self.platform);
	self.displayName = account.displayName.isEmpty() ? text("Chat.You") : account.displayName;
	self.login = account.login;
	self.text = message.trimmed();
	self.isSelf = true;
	self.role = ChatRole::Broadcaster; /* tapé dans le dock : c'est le streamer */
	emit messageForDock(self);
	runCommands(self, sent);
}

void StreamCompanion::onIncomingMessage(const ChatMessage &message)
{
	emit messageForDock(message);
	runCommands(message, {message.platform});
}

void StreamCompanion::runCommands(const ChatMessage &message, const QList<Platform> &replyTo)
{
	const std::optional<QString> reply = commands.handle(message, client(message.platform)->channelLabel());
	if (!reply || reply->trimmed().isEmpty()) {
		return;
	}

	/* Pas de sendChatMessage() ici : une réponse ne doit jamais déclencher
	 * une autre commande. La réponse part là où la commande a été tapée. */
	const QList<Platform> sent = postToChat(*reply, replyTo);
	for (Platform p : replyTo) {
		if (sent.contains(p)) {
			continue;
		}
		systemNote(text("Chat.CommandReadOnly").arg(*reply), p);
	}
	if (sent.isEmpty()) {
		return;
	}

	ChatMessage bot;
	bot.platform = sent.first();
	bot.allPlatforms = sent.size() > 1;
	const Account account = accountStore->account(bot.platform);
	bot.displayName = account.displayName.isEmpty() ? text("Chat.You") : account.displayName;
	bot.text = *reply;
	bot.isSelf = true;
	bot.role = ChatRole::Broadcaster;
	emit messageForDock(bot);
}

bool StreamCompanion::alertEnabled(AlertType type) const
{
	switch (type) {
	case AlertType::Follow:
		return currentConfig.alertFollows;
	case AlertType::Subscription:
		return currentConfig.alertSubs;
	case AlertType::GiftSub:
		return currentConfig.alertGifts;
	case AlertType::Raid:
		return currentConfig.alertRaids;
	case AlertType::Bits:
		return currentConfig.alertBits;
	case AlertType::Tip:
		return currentConfig.alertTips;
	}
	return false;
}

void StreamCompanion::onIncomingAlert(const StreamAlert &alert)
{
	if (alertEnabled(alert.type)) {
		triggerAlert(alert, false);
	}
}

void StreamCompanion::systemNote(const QString &message, Platform platform)
{
	ChatMessage note;
	note.platform = platform;
	note.isSystem = true;
	note.text = message;
	emit messageForDock(note);
}

void StreamCompanion::triggerAlert(const StreamAlert &alert, bool isTest)
{
	BroadcastAlert(alert);

	QString line = AlertRenderer::titleFor(alert.type) + QStringLiteral(" — ") + alert.user;
	if (!alert.detail.isEmpty()) {
		line += QStringLiteral(" · ") + alert.detail;
	}
	if (isTest) {
		line += QStringLiteral(" (") + text("Alert.TestSuffix") + QStringLiteral(")");
	}
	systemNote(line, alert.platform);
}

void StreamCompanion::openSettings(QWidget *parent)
{
	if (!parent) {
		parent = static_cast<QWidget *>(obs_frontend_get_main_window());
	}
	SettingsDialog dialog(currentConfig, parent);
	if (dialog.exec() == QDialog::Accepted) {
		applyConfig(dialog.editedConfig());
	}
}

void StreamCompanion::onStreamingStarted()
{
	commands.setStreamStart(QDateTime::currentDateTimeUtc());
	/* YouTube : le live vient peut-être de démarrer, on recherche le chat. */
	if (currentConfig.platform(Platform::YouTube).enabled &&
	    youtube->state() != ChatPlatformClient::State::Connected) {
		connectPlatform(Platform::YouTube);
	}
}

void StreamCompanion::onStreamingStopped()
{
	commands.setStreamStart(QDateTime());
}

void StreamCompanion::shutdown()
{
	disconnectAll();
	accountStore->cancelLogin();
}

/* --- Module OBS --------------------------------------------------------- */

bool obs_module_load(void)
{
	RegisterAlertsSource();

	auto *mainWindow = static_cast<QMainWindow *>(obs_frontend_get_main_window());
	companionInstance = new StreamCompanion(mainWindow);

	auto *dock = new ChatDock(companionInstance, mainWindow);
	obs_frontend_add_dock_by_id(kDockId, obs_module_text("Dock.Title"), dock);

	obs_frontend_add_tools_menu_item(
		obs_module_text("Menu.Settings"),
		[](void *) {
			if (companionInstance) {
				companionInstance->openSettings();
			}
		},
		nullptr);

	obs_frontend_add_event_callback(frontendEvent, nullptr);

	if (companionInstance->config().autoConnect) {
		companionInstance->connectAll();
	}

	blog(LOG_INFO, "[stream-companion] chargé");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
}
