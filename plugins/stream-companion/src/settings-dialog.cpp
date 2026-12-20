#include "settings-dialog.hpp"
#include "alert-renderer.hpp"
#include "accounts.hpp"
#include "stream-companion.hpp"

#include <obs-module.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

namespace {

QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

enum Column {
	ColEnabled = 0,
	ColTrigger = 1,
	ColResponse = 2,
	ColRole = 3,
	ColCooldown = 4,
	ColCount = 5,
};

QLabel *makeHint(const QString &content, QWidget *parent)
{
	auto *label = new QLabel(content, parent);
	label->setWordWrap(true);
	label->setTextFormat(Qt::RichText);
	label->setOpenExternalLinks(true);
	label->setProperty("class", "text-muted"); /* classe de style des thèmes OBS */
	return label;
}

} // namespace

SettingsDialog::SettingsDialog(const CompanionConfig &config, QWidget *parent) : QDialog(parent), initial(config)
{
	setWindowTitle(text("Settings.Title"));
	setMinimumSize(680, 560);

	auto *tabs = new QTabWidget(this);
	tabs->addTab(buildAccountsTab(), text("Settings.Tab.Accounts"));
	tabs->addTab(buildCommandsTab(), text("Settings.Tab.Commands"));
	tabs->addTab(buildAlertsTab(), text("Settings.Tab.Alerts"));

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(tabs, 1);
	layout->addWidget(buttons);
}

QWidget *SettingsDialog::buildAccountsTab()
{
	auto *content = new QWidget(this);
	auto *layout = new QVBoxLayout(content);

	layout->addWidget(makeHint(text("Settings.Accounts.Intro"), content));
	for (Platform p : kAllPlatforms) {
		layout->addWidget(buildPlatformBox(p, content));
	}

	autoConnectCheck = new QCheckBox(text("Settings.Twitch.AutoConnect"), content);
	autoConnectCheck->setChecked(initial.autoConnect);
	layout->addWidget(autoConnectCheck);

	layout->addWidget(buildAppsBox(content));
	layout->addStretch(1);

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidget(content);

	if (AccountStore *store = AccountStore::instance()) {
		connect(store, &AccountStore::accountChanged, this, &SettingsDialog::refreshAccount);
		connect(store, &AccountStore::loginStatus, this, [this](Platform p, const QString &message) {
			platformWidgets[p].status->setText(message);
			platformWidgets[p].status->setVisible(true);
		});
		connect(store, &AccountStore::loginFailed, this, [this](Platform p, const QString &error) {
			platformWidgets[p].status->setText(text("Accounts.Failed").arg(platformName(p), error));
			platformWidgets[p].status->setVisible(true);
			refreshAccount(p);
		});
	}
	for (Platform p : kAllPlatforms) {
		refreshAccount(p);
	}
	return scroll;
}

QWidget *SettingsDialog::buildPlatformBox(Platform platform, QWidget *parent)
{
	const PlatformSettings settings = initial.platform(platform);
	PlatformWidgets w;

	auto *box = new QGroupBox(platformName(platform), parent);
	auto *form = new QFormLayout(box);

	w.enabled = new QCheckBox(text("Settings.Accounts.Enable").arg(platformName(platform)), box);
	w.enabled->setChecked(settings.enabled);
	form->addRow(w.enabled);

	w.account = new QLabel(box);
	w.account->setTextFormat(Qt::PlainText);
	w.loginButton = new QPushButton(box);
	connect(w.loginButton, &QPushButton::clicked, this, [this, platform]() {
		AccountStore *store = AccountStore::instance();
		if (!store) {
			return;
		}
		if (store->isConnected(platform)) {
			store->logout(platform);
		} else {
			/* Les identifiants d'app ont pu être modifiés dans cette fenêtre. */
			store->setCredentials(editedApps());
			platformWidgets[platform].loginButton->setText(text("Settings.Accounts.Waiting"));
			store->login(platform);
		}
	});
	auto *accountRow = new QHBoxLayout();
	accountRow->addWidget(w.account, 1);
	accountRow->addWidget(w.loginButton);
	form->addRow(text("Settings.Accounts.Account"), accountRow);

	w.status = new QLabel(box);
	w.status->setWordWrap(true);
	w.status->setTextInteractionFlags(Qt::TextSelectableByMouse);
	w.status->setVisible(false);
	form->addRow(w.status);

	w.channel = new QLineEdit(settings.channel, box);
	switch (platform) {
	case Platform::Twitch:
		w.channel->setPlaceholderText(text("Settings.Accounts.ChannelOwn"));
		form->addRow(text("Settings.Twitch.Channel"), w.channel);
		break;
	case Platform::YouTube:
		w.channel->setPlaceholderText(text("Settings.Accounts.YouTubeVideo"));
		form->addRow(text("Settings.Accounts.YouTubeVideoLabel"), w.channel);
		break;
	case Platform::Kick:
		w.channel->setPlaceholderText(text("Settings.Accounts.ChannelOwn"));
		form->addRow(text("Settings.Twitch.Channel"), w.channel);
		w.chatroom = new QLineEdit(settings.kickChatroomId, box);
		w.chatroom->setPlaceholderText(text("Settings.Accounts.KickChatroomAuto"));
		form->addRow(text("Settings.Accounts.KickChatroom"), w.chatroom);
		break;
	}

	if (platform == Platform::Twitch) {
		/* Repli sans application Twitch enregistrée. */
		auto *manualToggle = new QPushButton(text("Settings.Accounts.Manual"), box);
		manualToggle->setCheckable(true);
		manualToggle->setFlat(true);
		auto *manual = new QWidget(box);
		auto *manualForm = new QFormLayout(manual);
		manualForm->setContentsMargins(0, 0, 0, 0);
		manualLoginEdit = new QLineEdit(initial.twitchManualLogin, manual);
		manualLoginEdit->setPlaceholderText(text("Settings.Twitch.LoginPlaceholder"));
		manualTokenEdit = new QLineEdit(initial.twitchManualToken, manual);
		manualTokenEdit->setEchoMode(QLineEdit::Password);
		manualTokenEdit->setPlaceholderText(QStringLiteral("oauth:…"));
		manualForm->addRow(text("Settings.Twitch.Login"), manualLoginEdit);
		manualForm->addRow(text("Settings.Twitch.Token"), manualTokenEdit);
		manualForm->addRow(makeHint(text("Settings.Twitch.Hint"), manual));
		manual->setVisible(!initial.twitchManualToken.isEmpty());
		manualToggle->setChecked(manual->isVisible());
		connect(manualToggle, &QPushButton::toggled, manual, &QWidget::setVisible);
		form->addRow(manualToggle);
		form->addRow(manual);
	}

	platformWidgets.insert(platform, w);
	return box;
}

QWidget *SettingsDialog::buildAppsBox(QWidget *parent)
{
	auto *wrapper = new QWidget(parent);
	auto *layout = new QVBoxLayout(wrapper);
	layout->setContentsMargins(0, 0, 0, 0);

	auto *toggle = new QPushButton(text("Settings.Apps.Title"), wrapper);
	toggle->setCheckable(true);
	toggle->setFlat(true);
	layout->addWidget(toggle, 0, Qt::AlignLeft);

	auto *box = new QGroupBox(wrapper);
	auto *form = new QFormLayout(box);
	twitchClientIdEdit = new QLineEdit(initial.apps.twitchClientId, box);
	youtubeClientIdEdit = new QLineEdit(initial.apps.youtubeClientId, box);
	youtubeClientSecretEdit = new QLineEdit(initial.apps.youtubeClientSecret, box);
	youtubeClientSecretEdit->setEchoMode(QLineEdit::Password);
	kickClientIdEdit = new QLineEdit(initial.apps.kickClientId, box);
	kickClientSecretEdit = new QLineEdit(initial.apps.kickClientSecret, box);
	kickClientSecretEdit->setEchoMode(QLineEdit::Password);
	form->addRow(makeHint(text("Settings.Apps.Hint").arg(AccountStore::redirectUri()), box));
	form->addRow(QStringLiteral("Twitch Client ID"), twitchClientIdEdit);
	form->addRow(QStringLiteral("YouTube Client ID"), youtubeClientIdEdit);
	form->addRow(QStringLiteral("YouTube Client Secret"), youtubeClientSecretEdit);
	form->addRow(QStringLiteral("Kick Client ID"), kickClientIdEdit);
	form->addRow(QStringLiteral("Kick Client Secret"), kickClientSecretEdit);
	layout->addWidget(box);

	/* Replié par défaut, sauf s'il manque des identifiants. */
	const bool missing = initial.apps.twitchClientId.isEmpty() || initial.apps.youtubeClientId.isEmpty() ||
			     initial.apps.kickClientId.isEmpty();
	box->setVisible(missing);
	toggle->setChecked(missing);
	connect(toggle, &QPushButton::toggled, box, &QWidget::setVisible);
	return wrapper;
}

void SettingsDialog::refreshAccount(Platform platform)
{
	if (!platformWidgets.contains(platform)) {
		return;
	}
	PlatformWidgets &w = platformWidgets[platform];
	AccountStore *store = AccountStore::instance();
	const Account account = store ? store->account(platform) : Account();
	if (account.isValid()) {
		w.account->setText(text("Settings.Accounts.ConnectedAs")
					   .arg(account.displayName.isEmpty() ? account.login : account.displayName));
		w.loginButton->setText(text("Settings.Accounts.Logout"));
	} else {
		w.account->setText(text("Settings.Accounts.NotConnected"));
		w.loginButton->setText(text("Settings.Accounts.Login"));
	}
}

AppCredentials SettingsDialog::editedApps() const
{
	AppCredentials apps;
	apps.twitchClientId = twitchClientIdEdit->text().trimmed();
	apps.youtubeClientId = youtubeClientIdEdit->text().trimmed();
	apps.youtubeClientSecret = youtubeClientSecretEdit->text().trimmed();
	apps.kickClientId = kickClientIdEdit->text().trimmed();
	apps.kickClientSecret = kickClientSecretEdit->text().trimmed();
	return apps;
}

QWidget *SettingsDialog::buildCommandsTab()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);

	commandsEnabledCheck = new QCheckBox(text("Settings.Commands.Enabled"), page);
	commandsEnabledCheck->setChecked(initial.commandsEnabled);
	layout->addWidget(commandsEnabledCheck);

	commandsTable = new QTableWidget(0, ColCount, page);
	commandsTable->setHorizontalHeaderLabels({QString(), text("Settings.Commands.Trigger"),
						  text("Settings.Commands.Response"), text("Settings.Commands.Role"),
						  text("Settings.Commands.Cooldown")});
	commandsTable->verticalHeader()->setVisible(false);
	commandsTable->setSelectionBehavior(QAbstractItemView::SelectRows);
	commandsTable->horizontalHeader()->setSectionResizeMode(ColEnabled, QHeaderView::ResizeToContents);
	commandsTable->horizontalHeader()->setSectionResizeMode(ColTrigger, QHeaderView::Interactive);
	commandsTable->horizontalHeader()->setSectionResizeMode(ColResponse, QHeaderView::Stretch);
	commandsTable->horizontalHeader()->setSectionResizeMode(ColRole, QHeaderView::ResizeToContents);
	commandsTable->horizontalHeader()->setSectionResizeMode(ColCooldown, QHeaderView::ResizeToContents);
	commandsTable->setColumnWidth(ColTrigger, 120);
	for (const ChatCommand &cmd : initial.commands) {
		addCommandRow(cmd);
	}
	layout->addWidget(commandsTable, 1);

	auto *addButton = new QPushButton(text("Settings.Commands.Add"), page);
	auto *removeButton = new QPushButton(text("Settings.Commands.Remove"), page);
	connect(addButton, &QPushButton::clicked, this, [this]() {
		ChatCommand cmd;
		cmd.trigger = QStringLiteral("!nouvelle");
		addCommandRow(cmd);
		commandsTable->scrollToBottom();
		commandsTable->editItem(commandsTable->item(commandsTable->rowCount() - 1, ColTrigger));
	});
	connect(removeButton, &QPushButton::clicked, this, [this]() {
		const int row = commandsTable->currentRow();
		if (row >= 0) {
			commandsTable->removeRow(row);
		}
	});
	auto *buttons = new QHBoxLayout();
	buttons->addWidget(addButton);
	buttons->addWidget(removeButton);
	buttons->addStretch(1);
	layout->addLayout(buttons);

	layout->addWidget(makeHint(text("Settings.Commands.Hint"), page));
	return page;
}

void SettingsDialog::addCommandRow(const ChatCommand &cmd)
{
	const int row = commandsTable->rowCount();
	commandsTable->insertRow(row);

	auto *enabled = new QTableWidgetItem();
	enabled->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
	enabled->setCheckState(cmd.enabled ? Qt::Checked : Qt::Unchecked);
	commandsTable->setItem(row, ColEnabled, enabled);
	commandsTable->setItem(row, ColTrigger, new QTableWidgetItem(cmd.trigger));
	commandsTable->setItem(row, ColResponse, new QTableWidgetItem(cmd.response));

	auto *role = new QComboBox(commandsTable);
	role->addItem(text("Role.Everyone"), int(ChatRole::Everyone));
	role->addItem(text("Role.Subscriber"), int(ChatRole::Subscriber));
	role->addItem(text("Role.Vip"), int(ChatRole::Vip));
	role->addItem(text("Role.Moderator"), int(ChatRole::Moderator));
	role->addItem(text("Role.Broadcaster"), int(ChatRole::Broadcaster));
	role->setCurrentIndex(qMax(0, role->findData(int(cmd.minRole))));
	commandsTable->setCellWidget(row, ColRole, role);

	auto *cooldown = new QSpinBox(commandsTable);
	cooldown->setRange(0, 3600);
	cooldown->setSuffix(QStringLiteral(" s"));
	cooldown->setValue(cmd.cooldownSeconds);
	commandsTable->setCellWidget(row, ColCooldown, cooldown);
}

QWidget *SettingsDialog::buildAlertsTab()
{
	auto *page = new QWidget(this);
	auto *layout = new QVBoxLayout(page);

	layout->addWidget(makeHint(text("Settings.Alerts.Intro"), page));

	struct Row {
		QCheckBox **check;
		bool value;
		AlertType type;
	};
	const Row rows[] = {
		{&followsCheck, initial.alertFollows, AlertType::Follow},
		{&subsCheck, initial.alertSubs, AlertType::Subscription},
		{&giftsCheck, initial.alertGifts, AlertType::GiftSub},
		{&raidsCheck, initial.alertRaids, AlertType::Raid},
		{&bitsCheck, initial.alertBits, AlertType::Bits},
		{&tipsCheck, initial.alertTips, AlertType::Tip},
	};
	for (const Row &row : rows) {
		auto *line = new QHBoxLayout();
		*row.check = new QCheckBox(AlertRenderer::titleFor(row.type), page);
		(*row.check)->setChecked(row.value);
		auto *test = new QPushButton(text("Settings.Alerts.Test"), page);
		const AlertType type = row.type;
		connect(test, &QPushButton::clicked, this, [type]() {
			if (StreamCompanion *companion = StreamCompanion::instance()) {
				companion->triggerAlert(AlertRenderer::sampleAlert(type), true);
			}
		});
		line->addWidget(*row.check, 1);
		line->addWidget(test);
		layout->addLayout(line);
	}

	layout->addWidget(makeHint(text("Settings.Alerts.FollowsNote"), page));
	layout->addStretch(1);
	return page;
}

CompanionConfig SettingsDialog::editedConfig() const
{
	CompanionConfig config = initial;
	for (Platform p : kAllPlatforms) {
		const PlatformWidgets &w = platformWidgets[p];
		PlatformSettings settings;
		settings.enabled = w.enabled->isChecked();
		settings.channel = w.channel->text().trimmed();
		if (p != Platform::YouTube) {
			settings.channel = settings.channel.toLower();
			if (settings.channel.startsWith(QLatin1Char('#'))) {
				settings.channel.remove(0, 1);
			}
		}
		if (w.chatroom) {
			settings.kickChatroomId = w.chatroom->text().trimmed();
		}
		config.platforms.insert(p, settings);
	}
	config.twitchManualLogin = manualLoginEdit->text().trimmed();
	config.twitchManualToken = manualTokenEdit->text().trimmed();
	config.autoConnect = autoConnectCheck->isChecked();
	config.apps = editedApps();

	config.commandsEnabled = commandsEnabledCheck->isChecked();
	config.commands.clear();
	for (int row = 0; row < commandsTable->rowCount(); ++row) {
		ChatCommand cmd;
		cmd.enabled = commandsTable->item(row, ColEnabled)->checkState() == Qt::Checked;
		cmd.trigger = commandsTable->item(row, ColTrigger)->text().trimmed().section(QLatin1Char(' '), 0, 0);
		if (!cmd.trigger.isEmpty() && !cmd.trigger.startsWith(QLatin1Char('!'))) {
			cmd.trigger.prepend(QLatin1Char('!'));
		}
		cmd.response = commandsTable->item(row, ColResponse)->text().trimmed();
		if (auto *role = qobject_cast<QComboBox *>(commandsTable->cellWidget(row, ColRole))) {
			cmd.minRole = static_cast<ChatRole>(role->currentData().toInt());
		}
		if (auto *cooldown = qobject_cast<QSpinBox *>(commandsTable->cellWidget(row, ColCooldown))) {
			cmd.cooldownSeconds = cooldown->value();
		}
		if (cmd.trigger.size() > 1 && !cmd.response.isEmpty()) {
			config.commands.append(cmd);
		}
	}

	config.alertFollows = followsCheck->isChecked();
	config.alertSubs = subsCheck->isChecked();
	config.alertGifts = giftsCheck->isChecked();
	config.alertRaids = raidsCheck->isChecked();
	config.alertBits = bitsCheck->isChecked();
	config.alertTips = tipsCheck->isChecked();
	return config;
}
