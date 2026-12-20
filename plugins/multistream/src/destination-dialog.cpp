#include "destination-dialog.hpp"

#include <obs-module.h>

#include <QComboBox>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>

namespace {
QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}
} // namespace

DestinationDialog::DestinationDialog(const Destination &destination, QWidget *parent)
	: QDialog(parent),
	  initial(destination)
{
	setWindowTitle(destination.server.isEmpty() && destination.key.isEmpty()
			       ? text("Multistream.Dialog.AddTitle")
			       : text("Multistream.Dialog.EditTitle"));
	setMinimumWidth(460);

	platformCombo = new QComboBox(this);
	for (const PlatformInfo &info : allPlatforms()) {
		platformCombo->addItem(QString::fromUtf8(info.displayName), int(info.platform));
	}
	platformCombo->setCurrentIndex(platformCombo->findData(int(destination.platform)));

	labelEdit = new QLineEdit(destination.label, this);
	labelEdit->setPlaceholderText(text("Multistream.Dialog.LabelPlaceholder"));

	serverCombo = new QComboBox(this);
	serverCombo->setEditable(true);
	serverCombo->setInsertPolicy(QComboBox::NoInsert);

	keyEdit = new QLineEdit(destination.key, this);
	keyEdit->setEchoMode(QLineEdit::Password);
	showKeyButton = new QPushButton(text("Multistream.Dialog.Show"), this);
	showKeyButton->setCheckable(true);
	connect(showKeyButton, &QPushButton::toggled, this, [this](bool show) {
		keyEdit->setEchoMode(show ? QLineEdit::Normal : QLineEdit::Password);
		showKeyButton->setText(show ? text("Multistream.Dialog.Hide") : text("Multistream.Dialog.Show"));
	});
	auto *keyRow = new QHBoxLayout();
	keyRow->addWidget(keyEdit, 1);
	keyRow->addWidget(showKeyButton);

	keyPageButton = new QPushButton(text("Multistream.Dialog.KeyPage"), this);
	keyPageButton->setFlat(true);
	connect(keyPageButton, &QPushButton::clicked, this, [this]() {
		const auto platform = Platform(platformCombo->currentData().toInt());
		const char *url = platformInfo(platform).keyPageUrl;
		if (url && *url) {
			QDesktopServices::openUrl(QUrl(QString::fromUtf8(url)));
		}
	});

	fetchButton = new QPushButton(text("Multistream.Dialog.Fetch"), this);
	connect(fetchButton, &QPushButton::clicked, this, &DestinationDialog::onFetchClicked);
	accountLabel = new QLabel(this);
	accountLabel->setObjectName("multistreamAccountHint");
	accountLabel->setWordWrap(true);

	auto *accountRow = new QHBoxLayout();
	accountRow->addWidget(fetchButton);
	accountRow->addWidget(keyPageButton);
	accountRow->addStretch(1);

	platformHint = new QLabel(this);
	platformHint->setWordWrap(true);
	platformHint->setObjectName("multistreamPlatformHint");

	auto *form = new QFormLayout();
	form->addRow(text("Multistream.Dialog.Platform"), platformCombo);
	form->addRow(text("Multistream.Dialog.Label"), labelEdit);
	form->addRow(text("Multistream.Dialog.Server"), serverCombo);
	form->addRow(text("Multistream.Dialog.Key"), keyRow);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

	auto *layout = new QVBoxLayout(this);
	layout->addLayout(form);
	layout->addLayout(accountRow);
	layout->addWidget(accountLabel);
	layout->addWidget(platformHint);
	layout->addStretch(1);
	layout->addWidget(buttons);

	connect(platformCombo, &QComboBox::currentIndexChanged, this, &DestinationDialog::onPlatformChanged);
	connect(&fetcher, &StreamKeyFetcher::fetched, this, [this](const QString &server, const QString &key) {
		serverCombo->setCurrentText(server);
		for (int i = 0; i < serverCombo->count(); ++i) {
			if (serverCombo->itemData(i).toString() == server) {
				serverCombo->setCurrentIndex(i);
			}
		}
		keyEdit->setText(key);
		fetchButton->setEnabled(true);
		accountLabel->setText(text("Multistream.Account.Fetched"));
	});
	connect(&fetcher, &StreamKeyFetcher::failed, this, [this](const QString &message) {
		fetchButton->setEnabled(true);
		accountLabel->setText(message);
	});

	onPlatformChanged();
	if (!destination.server.isEmpty()) {
		const int idx = serverCombo->findData(destination.server);
		if (idx >= 0) {
			serverCombo->setCurrentIndex(idx);
		} else {
			serverCombo->setCurrentText(destination.server);
		}
	}
}

void DestinationDialog::onPlatformChanged()
{
	const auto platform = Platform(platformCombo->currentData().toInt());
	const PlatformInfo &info = platformInfo(platform);

	serverCombo->clear();
	for (const auto &server : info.servers) {
		serverCombo->addItem(server.first, server.second);
	}
	serverCombo->lineEdit()->setPlaceholderText(QString::fromUtf8(info.serverPlaceholder));
	if (info.servers.isEmpty()) {
		serverCombo->setCurrentText(QString());
	}

	keyPageButton->setVisible(info.keyPageUrl && *info.keyPageUrl);

	switch (platform) {
	case Platform::TikTok:
		platformHint->setText(text("Multistream.Hint.TikTok"));
		break;
	case Platform::Kick:
		platformHint->setText(text("Multistream.Hint.Kick"));
		break;
	default:
		platformHint->clear();
		break;
	}
	platformHint->setVisible(!platformHint->text().isEmpty());
	updateAccountHint();
}

void DestinationDialog::updateAccountHint()
{
	const auto platform = Platform(platformCombo->currentData().toInt());
	const bool supported = StreamKeyFetcher::supports(platform);
	fetchButton->setVisible(supported);
	accountLabel->clear();
	if (!supported) {
		accountLabel->setVisible(false);
		return;
	}

	const LinkedAccount account = queryLinkedAccount(platform);
	if (!account.bridgeAvailable) {
		accountLabel->setText(text("Multistream.Account.NoBridge"));
		fetchButton->setEnabled(false);
	} else if (!account.connected) {
		accountLabel->setText(text("Multistream.Account.NotConnected"));
		fetchButton->setEnabled(false);
	} else {
		accountLabel->setText(text("Multistream.Account.ConnectedAs").arg(account.login));
		fetchButton->setEnabled(true);
	}
	accountLabel->setVisible(true);
}

void DestinationDialog::onFetchClicked()
{
	fetchButton->setEnabled(false);
	accountLabel->setText(text("Multistream.Account.Fetching"));
	fetcher.fetch(Platform(platformCombo->currentData().toInt()));
}

Destination DestinationDialog::destination() const
{
	Destination dest = initial;
	if (dest.uid.isEmpty()) {
		dest.uid = QUuid::createUuid().toString(QUuid::WithoutBraces);
	}
	dest.platform = Platform(platformCombo->currentData().toInt());
	dest.label = labelEdit->text().trimmed();

	/* Si le texte affiché correspond à un serveur proposé, on garde son URL. */
	const int idx = serverCombo->findText(serverCombo->currentText());
	dest.server = idx >= 0 ? serverCombo->itemData(idx).toString() : serverCombo->currentText().trimmed();
	dest.key = keyEdit->text().trimmed();
	return dest;
}
