#include "chat-dock.hpp"
#include "alert-renderer.hpp"
#include "stream-companion.hpp"

#include <obs-module.h>

#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScrollBar>
#include <QTextBrowser>
#include <QTime>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

/* Couleurs de pseudo par défaut (Twitch n'en fournit pas toujours). */
const QColor kNamePalette[] = {
	QColor(0xa7, 0x8b, 0xfa), QColor(0x60, 0xa5, 0xfa), QColor(0x34, 0xd3, 0x99), QColor(0xfb, 0xbf, 0x24),
	QColor(0xf4, 0x72, 0xb6), QColor(0x22, 0xd3, 0xee), QColor(0xfb, 0x92, 0x3c), QColor(0xa3, 0xe6, 0x35),
};

QString rolePill(ChatRole role)
{
	const char *key = nullptr;
	const char *color = nullptr;
	switch (role) {
	case ChatRole::Broadcaster:
		key = "Chat.Badge.Broadcaster";
		color = "#e11d48";
		break;
	case ChatRole::Moderator:
		key = "Chat.Badge.Moderator";
		color = "#16a34a";
		break;
	case ChatRole::Vip:
		key = "Chat.Badge.Vip";
		color = "#db2777";
		break;
	case ChatRole::Subscriber:
		key = "Chat.Badge.Subscriber";
		color = "#7c3aed";
		break;
	case ChatRole::Everyone:
		return QString();
	}
	return QStringLiteral("<span style=\"background-color:%1; color:white; font-size:small; font-weight:600;\">"
			      "&nbsp;%2&nbsp;</span> ")
		.arg(QLatin1String(color), text(key).toHtmlEscaped());
}

} // namespace

ChatDock::ChatDock(StreamCompanion *companion_, QWidget *parent) : QWidget(parent), companion(companion_)
{
	setObjectName(QStringLiteral("streamCompanionChatDock"));
	setMinimumSize(220, 200);

	/* En-tête : état + chaîne + actions. */
	statusDot = new QLabel(this);
	statusDot->setObjectName(QStringLiteral("streamCompanionStatusDot"));
	statusDot->setFixedSize(10, 10);

	channelLabel = new QLabel(this);
	channelLabel->setObjectName(QStringLiteral("streamCompanionChannel"));
	channelLabel->setTextFormat(Qt::PlainText);
	QFont headerFont = channelLabel->font();
	headerFont.setWeight(QFont::DemiBold);
	channelLabel->setFont(headerFont);

	connectButton = new QToolButton(this);
	connectButton->setAutoRaise(true);
	connect(connectButton, &QToolButton::clicked, this, &ChatDock::onConnectToggled);

	alertsButton = new QToolButton(this);
	alertsButton->setAutoRaise(true);
	alertsButton->setText(QStringLiteral("⚡"));
	alertsButton->setToolTip(text("Dock.TestAlerts"));
	alertsButton->setPopupMode(QToolButton::InstantPopup);
	auto *alertsMenu = new QMenu(alertsButton);
	const AlertType types[] = {AlertType::Follow, AlertType::Subscription, AlertType::GiftSub, AlertType::Raid,
				   AlertType::Bits};
	for (AlertType type : types) {
		alertsMenu->addAction(AlertRenderer::titleFor(type), this, [this, type]() {
			if (companion) {
				companion->triggerAlert(AlertRenderer::sampleAlert(type), true);
			}
		});
	}
	alertsButton->setMenu(alertsMenu);

	settingsButton = new QToolButton(this);
	settingsButton->setAutoRaise(true);
	settingsButton->setText(QStringLiteral("⚙"));
	settingsButton->setToolTip(text("Menu.Settings"));
	connect(settingsButton, &QToolButton::clicked, this, [this]() {
		if (companion) {
			companion->openSettings(this);
		}
	});

	auto *header = new QHBoxLayout();
	header->setContentsMargins(8, 6, 4, 6);
	header->setSpacing(6);
	header->addWidget(statusDot);
	header->addWidget(channelLabel, 1);
	header->addWidget(connectButton);
	header->addWidget(alertsButton);
	header->addWidget(settingsButton);

	/* Fil de discussion. */
	log = new QTextBrowser(this);
	log->setObjectName(QStringLiteral("streamCompanionChatLog"));
	log->setOpenExternalLinks(true);
	log->setFrameShape(QFrame::NoFrame);
	log->document()->setMaximumBlockCount(500);
	log->document()->setDocumentMargin(8);

	/* Saisie. */
	input = new QLineEdit(this);
	input->setObjectName(QStringLiteral("streamCompanionChatInput"));
	input->setMaxLength(500);
	input->setClearButtonEnabled(true);
	connect(input, &QLineEdit::returnPressed, this, &ChatDock::onSubmit);

	auto *footer = new QHBoxLayout();
	footer->setContentsMargins(6, 4, 6, 6);
	footer->addWidget(input);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addLayout(header);
	layout->addWidget(log, 1);
	layout->addLayout(footer);

	if (companion) {
		connect(companion, &StreamCompanion::messageForDock, this, &ChatDock::appendMessage);
		connect(companion, &StreamCompanion::configChanged, this, &ChatDock::refreshHeader);
		connect(companion->chatClient(), &TwitchChatClient::stateChanged, this, &ChatDock::onStateChanged);
	}

	onStateChanged(TwitchChatClient::State::Disconnected, QString());
}

void ChatDock::refreshHeader()
{
	if (!companion) {
		return;
	}
	const QString channel = companion->config().twitchChannel;
	channelLabel->setText(channel.isEmpty() ? text("Dock.NoChannel") : QStringLiteral("#") + channel);
	onStateChanged(companion->chatClient()->state(), QString());
}

void ChatDock::onStateChanged(TwitchChatClient::State state, const QString &detail)
{
	if (!companion) {
		return;
	}

	const QString channel = companion->config().twitchChannel;
	channelLabel->setText(channel.isEmpty() ? text("Dock.NoChannel") : QStringLiteral("#") + channel);

	QString color;
	QString tooltip;
	switch (state) {
	case TwitchChatClient::State::Connected:
		color = QStringLiteral("#22c55e");
		tooltip = text("Chat.Status.Connected");
		connectButton->setText(text("Dock.Disconnect"));
		break;
	case TwitchChatClient::State::Connecting:
		color = QStringLiteral("#f59e0b");
		tooltip = text("Chat.Status.Connecting");
		connectButton->setText(text("Dock.Disconnect"));
		break;
	case TwitchChatClient::State::Disconnected:
		color = QStringLiteral("#6b7280");
		tooltip = text("Chat.Status.Disconnected");
		connectButton->setText(text("Dock.Connect"));
		break;
	}
	statusDot->setStyleSheet(QStringLiteral("background-color:%1; border-radius:5px;").arg(color));
	statusDot->setToolTip(detail.isEmpty() ? tooltip : tooltip + QStringLiteral(" — ") + detail);

	const bool canSend = companion->chatClient()->canSend();
	input->setEnabled(canSend);
	input->setPlaceholderText(canSend ? text("Dock.Placeholder") : text("Dock.PlaceholderReadOnly"));

	if (!detail.isEmpty()) {
		ChatMessage note;
		note.isSystem = true;
		note.text = detail;
		appendMessage(note);
	}
}

void ChatDock::onConnectToggled()
{
	if (!companion) {
		return;
	}
	if (companion->config().twitchChannel.isEmpty()) {
		companion->openSettings(this);
		return;
	}
	if (companion->chatClient()->state() == TwitchChatClient::State::Disconnected) {
		companion->connectChat();
	} else {
		companion->disconnectChat();
	}
}

void ChatDock::onSubmit()
{
	const QString message = input->text().trimmed();
	if (message.isEmpty() || !companion) {
		return;
	}
	companion->sendChatMessage(message);
	input->clear();
}

QColor ChatDock::nameColor(const ChatMessage &message) const
{
	QColor color = message.color;
	if (!color.isValid()) {
		const size_t idx = qHash(message.login) % (sizeof(kNamePalette) / sizeof(kNamePalette[0]));
		color = kNamePalette[idx];
	}
	/* Lisibilité sur fond sombre : on éclaircit les couleurs trop foncées. */
	if (color.lightness() < 110) {
		color = QColor::fromHsl(color.hslHue(), color.hslSaturation(), 140);
	}
	return color;
}

QString ChatDock::formatMessage(const ChatMessage &message) const
{
	const QString time = QTime::currentTime().toString(QStringLiteral("HH:mm"));
	const QString timeHtml = QStringLiteral("<span style=\"color:#8a8f98;\">%1</span>&nbsp;&nbsp;").arg(time);
	const QString body = message.text.toHtmlEscaped();

	if (message.isSystem) {
		return timeHtml +
		       QStringLiteral("<span style=\"color:#a1a1aa; font-style:italic;\">%1</span>").arg(body);
	}

	const QString name = QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
				     .arg(nameColor(message).name(), message.displayName.toHtmlEscaped());
	const QString separator = message.isAction ? QStringLiteral(" ") : QStringLiteral(": ");
	const QString bodyHtml = message.isAction
					 ? QStringLiteral("<span style=\"color:%1; font-style:italic;\">%2</span>")
						   .arg(nameColor(message).name(), body)
					 : body;
	return timeHtml + rolePill(message.role) + name + separator + bodyHtml;
}

void ChatDock::appendMessage(const ChatMessage &message)
{
	QScrollBar *bar = log->verticalScrollBar();
	const bool atBottom = bar->value() >= bar->maximum() - 4;
	log->append(formatMessage(message));
	if (atBottom) {
		bar->setValue(bar->maximum());
	}
}
