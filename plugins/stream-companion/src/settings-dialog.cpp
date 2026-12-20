#include "settings-dialog.hpp"
#include "alert-renderer.hpp"
#include "stream-companion.hpp"

#include <obs-module.h>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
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
	setMinimumSize(640, 460);

	auto *tabs = new QTabWidget(this);
	tabs->addTab(buildTwitchTab(), text("Settings.Tab.Twitch"));
	tabs->addTab(buildCommandsTab(), text("Settings.Tab.Commands"));
	tabs->addTab(buildAlertsTab(), text("Settings.Tab.Alerts"));

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	auto *layout = new QVBoxLayout(this);
	layout->addWidget(tabs, 1);
	layout->addWidget(buttons);
}

QWidget *SettingsDialog::buildTwitchTab()
{
	auto *page = new QWidget(this);
	auto *form = new QFormLayout(page);

	channelEdit = new QLineEdit(initial.twitchChannel, page);
	channelEdit->setPlaceholderText(QStringLiteral("ma_chaine"));
	loginEdit = new QLineEdit(initial.twitchLogin, page);
	loginEdit->setPlaceholderText(text("Settings.Twitch.LoginPlaceholder"));
	tokenEdit = new QLineEdit(initial.twitchToken, page);
	tokenEdit->setEchoMode(QLineEdit::Password);
	tokenEdit->setPlaceholderText(QStringLiteral("oauth:…"));
	autoConnectCheck = new QCheckBox(text("Settings.Twitch.AutoConnect"), page);
	autoConnectCheck->setChecked(initial.autoConnect);

	form->addRow(text("Settings.Twitch.Channel"), channelEdit);
	form->addRow(text("Settings.Twitch.Login"), loginEdit);
	form->addRow(text("Settings.Twitch.Token"), tokenEdit);
	form->addRow(QString(), autoConnectCheck);
	form->addRow(makeHint(text("Settings.Twitch.Hint"), page));
	return page;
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
	config.twitchChannel = channelEdit->text().trimmed().toLower();
	if (config.twitchChannel.startsWith(QLatin1Char('#'))) {
		config.twitchChannel.remove(0, 1);
	}
	config.twitchLogin = loginEdit->text().trimmed();
	config.twitchToken = tokenEdit->text().trimmed();
	config.autoConnect = autoConnectCheck->isChecked();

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
	return config;
}
