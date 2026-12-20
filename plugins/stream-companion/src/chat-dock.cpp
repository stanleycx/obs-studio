#include "chat-dock.hpp"
#include "alert-renderer.hpp"
#include "stream-companion.hpp"

#include <obs-module.h>

#include <QComboBox>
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

/* Couleurs de pseudo par défaut (toutes les plateformes n'en fournissent pas). */
const QColor kNamePalette[] = {
	QColor(0xa7, 0x8b, 0xfa), QColor(0x60, 0xa5, 0xfa), QColor(0x34, 0xd3, 0x99), QColor(0xfb, 0xbf, 0x24),
	QColor(0xf4, 0x72, 0xb6), QColor(0x22, 0xd3, 0xee), QColor(0xfb, 0x92, 0x3c), QColor(0xa3, 0xe6, 0x35),
};

struct PlatformStyle {
	const char *shortName;
	const char *background;
	const char *foreground;
};

PlatformStyle styleFor(Platform platform)
{
	switch (platform) {
	case Platform::Twitch:
		return {"TW", "#9146ff", "#ffffff"};
	case Platform::YouTube:
		return {"YT", "#ff0033", "#ffffff"};
	case Platform::Kick:
		return {"KICK", "#53fc18", "#0b0e0f"};
	}
	return {"?", "#6b7280", "#ffffff"};
}

QString pill(const QString &label, const char *background, const char *foreground)
{
	return QStringLiteral("<span style=\"background-color:%1; color:%2; font-size:small; font-weight:700;\">"
			      "&nbsp;%3&nbsp;</span> ")
		.arg(QLatin1String(background), QLatin1String(foreground), label.toHtmlEscaped());
}

QString rolePill(ChatRole role)
{
	switch (role) {
	case ChatRole::Broadcaster:
		return pill(text("Chat.Badge.Broadcaster"), "#e11d48", "#ffffff");
	case ChatRole::Moderator:
		return pill(text("Chat.Badge.Moderator"), "#16a34a", "#ffffff");
	case ChatRole::Vip:
		return pill(text("Chat.Badge.Vip"), "#db2777", "#ffffff");
	case ChatRole::Subscriber:
		return pill(text("Chat.Badge.Subscriber"), "#7c3aed", "#ffffff");
	case ChatRole::Everyone:
		break;
	}
	return QString();
}

QString stateColor(ChatPlatformClient::State state)
{
	switch (state) {
	case ChatPlatformClient::State::Connected:
		return QStringLiteral("#22c55e");
	case ChatPlatformClient::State::Connecting:
		return QStringLiteral("#f59e0b");
	case ChatPlatformClient::State::Disconnected:
		break;
	}
	return QStringLiteral("#6b7280");
}

QString stateText(ChatPlatformClient::State state)
{
	switch (state) {
	case ChatPlatformClient::State::Connected:
		return text("Chat.Status.Connected");
	case ChatPlatformClient::State::Connecting:
		return text("Chat.Status.Connecting");
	case ChatPlatformClient::State::Disconnected:
		break;
	}
	return text("Chat.Status.Disconnected");
}

} // namespace

ChatDock::ChatDock(StreamCompanion *companion_, QWidget *parent) : QWidget(parent), companion(companion_)
{
	setObjectName(QStringLiteral("streamCompanionChatDock"));
	setMinimumSize(240, 200);

	/* En-tête : une pastille d'état par plateforme activée + actions. */
	statusLayout = new QHBoxLayout();
	statusLayout->setSpacing(6);
	for (Platform p : kAllPlatforms) {
		auto *chip = new QLabel(this);
		chip->setObjectName(QStringLiteral("streamCompanionStatusChip"));
		chip->setTextFormat(Qt::RichText);
		statusChips.insert(p, chip);
		statusLayout->addWidget(chip);
	}
	emptyLabel = new QLabel(text("Dock.NoPlatform"), this);
	emptyLabel->setProperty("class", "text-muted");
	statusLayout->addWidget(emptyLabel);

	connectButton = new QToolButton(this);
	connectButton->setAutoRaise(true);
	connect(connectButton, &QToolButton::clicked, this, &ChatDock::onConnectToggled);

	alertsButton = new QToolButton(this);
	alertsButton->setAutoRaise(true);
	alertsButton->setText(QStringLiteral("⚡"));
	alertsButton->setToolTip(text("Dock.TestAlerts"));
	alertsButton->setPopupMode(QToolButton::InstantPopup);
	auto *alertsMenu = new QMenu(alertsButton);
	const AlertType types[] = {AlertType::Follow, AlertType::Subscription, AlertType::GiftSub,
				   AlertType::Raid,   AlertType::Bits,         AlertType::Tip};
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
	header->addLayout(statusLayout);
	header->addStretch(1);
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

	/* Saisie : plateforme cible + message. */
	targetCombo = new QComboBox(this);
	targetCombo->setObjectName(QStringLiteral("streamCompanionTarget"));
	targetCombo->setToolTip(text("Dock.Target"));
	connect(targetCombo, &QComboBox::currentIndexChanged, this, &ChatDock::updateSendState);

	input = new QLineEdit(this);
	input->setObjectName(QStringLiteral("streamCompanionChatInput"));
	input->setMaxLength(500);
	input->setClearButtonEnabled(true);
	connect(input, &QLineEdit::returnPressed, this, &ChatDock::onSubmit);

	auto *footer = new QHBoxLayout();
	footer->setContentsMargins(6, 4, 6, 6);
	footer->setSpacing(4);
	footer->addWidget(targetCombo);
	footer->addWidget(input, 1);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->setSpacing(0);
	layout->addLayout(header);
	layout->addWidget(log, 1);
	layout->addLayout(footer);

	if (companion) {
		connect(companion, &StreamCompanion::messageForDock, this, &ChatDock::appendMessage);
		connect(companion, &StreamCompanion::configChanged, this, &ChatDock::refresh);
		connect(companion, &StreamCompanion::platformStateChanged, this, &ChatDock::onPlatformState);
		connect(companion->accounts(), &AccountStore::accountChanged, this, &ChatDock::refresh);
	}
	refresh();
}

void ChatDock::refresh()
{
	if (!companion) {
		return;
	}

	bool anyEnabled = false;
	for (Platform p : kAllPlatforms) {
		QLabel *chip = statusChips.value(p);
		const bool enabled = companion->config().platform(p).enabled;
		chip->setVisible(enabled);
		anyEnabled |= enabled;
		if (!enabled) {
			continue;
		}
		ChatPlatformClient *c = companion->client(p);
		chip->setText(QStringLiteral("<span style=\"color:%1;\">●</span> %2")
				      .arg(stateColor(c->state()), platformName(p).toHtmlEscaped()));
		QString tooltip = stateText(c->state());
		if (!c->channelLabel().isEmpty()) {
			tooltip = c->channelLabel() + QStringLiteral(" — ") + tooltip;
		}
		chip->setToolTip(tooltip);
	}
	emptyLabel->setVisible(!anyEnabled);
	connectButton->setText(companion->anyActive() ? text("Dock.Disconnect") : text("Dock.Connect"));

	/* Cible d'envoi : « Toutes » + chaque plateforme activée. */
	const QVariant previous = targetCombo->currentData();
	targetCombo->blockSignals(true);
	targetCombo->clear();
	targetCombo->addItem(text("Dock.TargetAll"), 0);
	for (Platform p : kAllPlatforms) {
		if (companion->config().platform(p).enabled) {
			targetCombo->addItem(platformName(p), int(p));
		}
	}
	const int index = targetCombo->findData(previous);
	targetCombo->setCurrentIndex(index >= 0 ? index : 0);
	targetCombo->setVisible(targetCombo->count() > 2);
	targetCombo->blockSignals(false);

	updateSendState();
}

void ChatDock::updateSendState()
{
	if (!companion) {
		return;
	}
	const int target = targetCombo->currentData().toInt();
	bool canSend = false;
	for (Platform p : kAllPlatforms) {
		if (!companion->config().platform(p).enabled) {
			continue;
		}
		if (target != 0 && target != int(p)) {
			continue;
		}
		canSend |= companion->client(p)->canSend();
	}
	input->setEnabled(canSend);
	input->setPlaceholderText(canSend ? text("Dock.Placeholder") : text("Dock.PlaceholderReadOnly"));
}

void ChatDock::onPlatformState(Platform platform, ChatPlatformClient::State, const QString &detail)
{
	refresh();
	if (!detail.isEmpty()) {
		ChatMessage note;
		note.platform = platform;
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
	if (companion->enabledClients().isEmpty()) {
		companion->openSettings(this);
		return;
	}
	if (companion->anyActive()) {
		companion->disconnectAll();
	} else {
		companion->connectAll();
	}
	refresh();
}

void ChatDock::onSubmit()
{
	const QString message = input->text().trimmed();
	if (message.isEmpty() || !companion) {
		return;
	}
	const int target = targetCombo->currentData().toInt();
	companion->sendChatMessage(message,
				   target == 0 ? std::nullopt : std::optional<Platform>(static_cast<Platform>(target)));
	input->clear();
}

QColor ChatDock::nameColor(const ChatMessage &message) const
{
	QColor color = message.color;
	if (!color.isValid()) {
		const size_t idx =
			qHash(message.login + message.displayName) % (sizeof(kNamePalette) / sizeof(kNamePalette[0]));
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

	const PlatformStyle style = styleFor(message.platform);
	const QString platformPill =
		message.allPlatforms ? pill(text("Dock.TargetAll"), "#3f3f46", "#ffffff")
				     : pill(QString::fromLatin1(style.shortName), style.background, style.foreground);

	if (message.isSystem) {
		return timeHtml + platformPill +
		       QStringLiteral("<span style=\"color:#a1a1aa; font-style:italic;\">%1</span>").arg(body);
	}

	const QString name = QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
				     .arg(nameColor(message).name(), message.displayName.toHtmlEscaped());
	const QString separator = message.isAction ? QStringLiteral(" ") : QStringLiteral(": ");
	const QString bodyHtml = message.isAction
					 ? QStringLiteral("<span style=\"color:%1; font-style:italic;\">%2</span>")
						   .arg(nameColor(message).name(), body)
					 : body;
	const QString line = timeHtml + platformPill + rolePill(message.role) + name + separator + bodyHtml;
	return message.isHistory ? QStringLiteral("<span style=\"opacity:0.6;\">%1</span>").arg(line) : line;
}

void ChatDock::appendMessage(const ChatMessage &message)
{
	QScrollBar *bar = log->verticalScrollBar();
	const bool atBottom = bar->value() >= bar->maximum() - 4;
	log->append(formatMessage(message));
	if (atBottom) {
		bar->setValue(bar->maximum());
	}
	updateSendState();
}
