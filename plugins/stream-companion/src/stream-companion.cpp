#include "stream-companion.hpp"
#include "alert-renderer.hpp"
#include "alerts-source.hpp"
#include "chat-dock.hpp"
#include "settings-dialog.hpp"

#include <obs-frontend-api.h>
#include <obs-module.h>

#include <QMainWindow>
#include <QPointer>

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("stream-companion", "en-US")

MODULE_EXPORT const char *obs_module_description(void)
{
	return "Chat, commandes de chat et alertes de stream intégrés";
}

namespace {
QPointer<StreamCompanion> companionInstance;
constexpr const char *kDockId = "stream-companion-chat";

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

	connect(&client, &TwitchChatClient::messageReceived, this, &StreamCompanion::onIncomingMessage);
	connect(&client, &TwitchChatClient::alertReceived, this, &StreamCompanion::onIncomingAlert);

	currentConfig = CompanionConfigStore::load();
	commands.setCommands(currentConfig.commands, currentConfig.commandsEnabled);
	if (obs_frontend_streaming_active()) {
		onStreamingStarted();
	}
}

StreamCompanion *StreamCompanion::instance()
{
	return companionInstance;
}

void StreamCompanion::applyConfig(const CompanionConfig &config)
{
	const bool connectionChanged = config.twitchChannel != currentConfig.twitchChannel ||
				       config.twitchLogin != currentConfig.twitchLogin ||
				       config.twitchToken != currentConfig.twitchToken;
	currentConfig = config;
	CompanionConfigStore::save(currentConfig);
	commands.setCommands(currentConfig.commands, currentConfig.commandsEnabled);

	if (connectionChanged && !currentConfig.twitchChannel.isEmpty()) {
		connectChat();
	} else if (currentConfig.twitchChannel.isEmpty()) {
		disconnectChat();
	}

	emit configChanged();
}

void StreamCompanion::connectChat()
{
	client.connectToChannel(currentConfig.twitchChannel, currentConfig.twitchLogin, currentConfig.twitchToken);
}

void StreamCompanion::disconnectChat()
{
	client.disconnectFromChannel();
}

void StreamCompanion::sendChatMessage(const QString &text)
{
	if (postToChat(text)) {
		runCommands(lastSent);
	}
}

bool StreamCompanion::postToChat(const QString &text)
{
	if (!client.sendMessage(text)) {
		return false;
	}

	/* Twitch ne renvoie pas nos propres messages : on les affiche localement. */
	ChatMessage self;
	self.login = currentConfig.twitchLogin.toLower();
	self.displayName = currentConfig.twitchLogin;
	self.text = text.trimmed();
	self.isSelf = true;
	/* Message tapé dans le dock : c'est le streamer, tous les droits. */
	self.role = ChatRole::Broadcaster;
	emit messageForDock(self);
	lastSent = self;
	return true;
}

void StreamCompanion::onIncomingMessage(const ChatMessage &message)
{
	emit messageForDock(message);
	runCommands(message);
}

void StreamCompanion::runCommands(const ChatMessage &message)
{
	const std::optional<QString> reply = commands.handle(message, client.channel());
	if (!reply || reply->trimmed().isEmpty()) {
		return;
	}

	if (!client.canSend()) {
		ChatMessage note;
		note.isSystem = true;
		note.text = QString::fromUtf8(obs_module_text("Chat.CommandReadOnly")).arg(*reply);
		emit messageForDock(note);
		return;
	}
	/* Pas de sendChatMessage() ici : une réponse ne doit jamais
	 * déclencher une autre commande. */
	postToChat(*reply);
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
	}
	return false;
}

void StreamCompanion::onIncomingAlert(const StreamAlert &alert)
{
	if (alertEnabled(alert.type)) {
		triggerAlert(alert, false);
	}
}

void StreamCompanion::triggerAlert(const StreamAlert &alert, bool isTest)
{
	BroadcastAlert(alert);

	ChatMessage note;
	note.isSystem = true;
	QString line = AlertRenderer::titleFor(alert.type) + QStringLiteral(" — ") + alert.user;
	if (!alert.detail.isEmpty()) {
		line += QStringLiteral(" · ") + alert.detail;
	}
	if (isTest) {
		line += QStringLiteral(" (") + QString::fromUtf8(obs_module_text("Alert.TestSuffix")) +
			QStringLiteral(")");
	}
	note.text = line;
	emit messageForDock(note);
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
}

void StreamCompanion::onStreamingStopped()
{
	commands.setStreamStart(QDateTime());
}

void StreamCompanion::shutdown()
{
	client.disconnectFromChannel();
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

	if (companionInstance->config().autoConnect && !companionInstance->config().twitchChannel.isEmpty()) {
		companionInstance->connectChat();
	}

	blog(LOG_INFO, "[stream-companion] chargé");
	return true;
}

void obs_module_unload(void)
{
	obs_frontend_remove_event_callback(frontendEvent, nullptr);
}
