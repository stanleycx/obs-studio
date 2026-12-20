#include "multistream-dock.hpp"
#include "destination-dialog.hpp"
#include "multistream-manager.hpp"

#include <obs-module.h>

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
QString text(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QColor stateColor(DestinationState state, bool enabled)
{
	if (!enabled) {
		return QColor(0x6B, 0x70, 0x78);
	}
	switch (state) {
	case DestinationState::Live:
		return QColor(0x2E, 0xCC, 0x71);
	case DestinationState::Connecting:
	case DestinationState::Reconnecting:
		return QColor(0xF3, 0x9C, 0x12);
	case DestinationState::Error:
		return QColor(0xE7, 0x4C, 0x3C);
	case DestinationState::Incomplete:
	case DestinationState::Duplicate:
		return QColor(0xF1, 0xC4, 0x0F);
	default:
		return QColor(0x8A, 0x8F, 0x98);
	}
}

void paintDot(QLabel *dot, const QColor &color)
{
	dot->setStyleSheet(QStringLiteral("background-color: %1; border-radius: 4px;").arg(color.name()));
}
} // namespace

MultistreamDock::MultistreamDock(MultistreamManager *manager_, QWidget *parent) : QWidget(parent), manager(manager_)
{
	setObjectName("multistreamDock");

	enableToggle = new QCheckBox(text("Multistream.Dock.Enable"), this);
	enableToggle->setObjectName("multistreamEnableToggle");
	enableToggle->setToolTip(text("Multistream.Dock.EnableTooltip"));
	connect(enableToggle, &QCheckBox::toggled, manager, &MultistreamManager::setEnabled);

	summary = new QLabel(this);
	summary->setObjectName("multistreamSummary");
	summary->setWordWrap(true);

	emptyLabel = new QLabel(text("Multistream.Dock.Empty"), this);
	emptyLabel->setWordWrap(true);
	emptyLabel->setAlignment(Qt::AlignCenter);

	auto *listHost = new QWidget(this);
	listLayout = new QVBoxLayout(listHost);
	listLayout->setContentsMargins(0, 0, 0, 0);
	listLayout->setSpacing(4);
	listLayout->addStretch(1);

	auto *scroll = new QScrollArea(this);
	scroll->setWidgetResizable(true);
	scroll->setFrameShape(QFrame::NoFrame);
	scroll->setWidget(listHost);

	auto *addButton = new QPushButton(text("Multistream.Dock.Add"), this);
	connect(addButton, &QPushButton::clicked, this, &MultistreamDock::addDestination);

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);
	layout->addWidget(enableToggle);
	layout->addWidget(summary);
	layout->addWidget(emptyLabel);
	layout->addWidget(scroll, 1);
	layout->addWidget(addButton);

	connect(manager, &MultistreamManager::configChanged, this, &MultistreamDock::rebuild);
	connect(manager, &MultistreamManager::statusChanged, this, &MultistreamDock::refreshStatus);
	rebuild();
}

void MultistreamDock::rebuild()
{
	const MultistreamConfig &config = manager->config();

	QSignalBlocker blocker(enableToggle);
	enableToggle->setChecked(config.enabled);

	for (const Row &row : rows) {
		row.widget->deleteLater();
	}
	rows.clear();

	for (const Destination &dest : config.destinations) {
		const QString uid = dest.uid;
		auto *rowWidget = new QWidget();
		rowWidget->setObjectName("multistreamRow");

		auto *dot = new QLabel(rowWidget);
		dot->setFixedSize(8, 8);

		auto *name = new QLabel(dest.displayName(), rowWidget);
		name->setObjectName("multistreamRowName");
		QFont bold = name->font();
		bold.setBold(true);
		name->setFont(bold);

		auto *platformTag = new QLabel(QString::fromUtf8(platformInfo(dest.platform).displayName), rowWidget);
		platformTag->setObjectName("multistreamRowPlatform");
		platformTag->setStyleSheet(QStringLiteral("color: %1;").arg(platformInfo(dest.platform).color.name()));

		auto *status = new QLabel(rowWidget);
		status->setObjectName("multistreamRowStatus");

		auto *enabled = new QCheckBox(rowWidget);
		enabled->setChecked(dest.enabled);
		enabled->setToolTip(text("Multistream.Dock.DestinationEnabled"));
		connect(enabled, &QCheckBox::toggled, this, [this, uid](bool on) { setDestinationEnabled(uid, on); });

		auto *edit = new QToolButton(rowWidget);
		edit->setText(text("Multistream.Dock.Edit"));
		edit->setAutoRaise(true);
		connect(edit, &QToolButton::clicked, this, [this, uid]() { editDestination(uid); });

		auto *remove = new QToolButton(rowWidget);
		remove->setText(QStringLiteral("✕"));
		remove->setToolTip(text("Multistream.Dock.Remove"));
		remove->setAutoRaise(true);
		connect(remove, &QToolButton::clicked, this, [this, uid]() { removeDestination(uid); });

		auto *textCol = new QVBoxLayout();
		textCol->setSpacing(0);
		auto *titleRow = new QHBoxLayout();
		titleRow->addWidget(name);
		titleRow->addWidget(platformTag);
		titleRow->addStretch(1);
		textCol->addLayout(titleRow);
		textCol->addWidget(status);

		auto *rowLayout = new QHBoxLayout(rowWidget);
		rowLayout->setContentsMargins(4, 4, 4, 4);
		rowLayout->addWidget(enabled);
		rowLayout->addWidget(dot);
		rowLayout->addLayout(textCol, 1);
		rowLayout->addWidget(edit);
		rowLayout->addWidget(remove);

		listLayout->insertWidget(listLayout->count() - 1, rowWidget);
		rows.insert(uid, Row{rowWidget, dot, status});
	}

	emptyLabel->setVisible(config.destinations.isEmpty());
	refreshStatus();
}

void MultistreamDock::refreshStatus()
{
	const MultistreamConfig &config = manager->config();
	int live = 0;

	for (const Destination &dest : config.destinations) {
		auto it = rows.find(dest.uid);
		if (it == rows.end()) {
			continue;
		}
		const DestinationStatus st = manager->status(dest.uid);
		const bool active = config.enabled && dest.enabled;
		QString line;
		if (!dest.enabled) {
			line = text("Multistream.Status.Disabled");
		} else if (st.state == DestinationState::Live) {
			++live;
			line = text("Multistream.Status.LiveStats").arg(int(st.kbps)).arg(st.droppedFrames);
		} else if (!st.message.isEmpty()) {
			line = st.message;
		} else if (!config.enabled) {
			line = text("Multistream.Status.MultistreamOff");
		} else {
			line = text("Multistream.Status.Ready");
		}
		it->status->setText(line);
		it->status->setToolTip(st.message);
		paintDot(it->dot, stateColor(st.state, active));
	}

	const QString mainName = manager->mainDestinationName();
	QString summaryText;
	if (!config.enabled) {
		summaryText = text("Multistream.Dock.SummaryOff");
	} else if (manager->streamingActive()) {
		summaryText = text("Multistream.Dock.SummaryLive").arg(live + 1);
	} else {
		summaryText = text("Multistream.Dock.SummaryReady");
	}
	if (!mainName.isEmpty()) {
		summaryText += QStringLiteral("\n") + text("Multistream.Dock.Main").arg(mainName);
	}
	summary->setText(summaryText);
}

void MultistreamDock::addDestination()
{
	Destination dest;
	dest.platform = Platform::YouTube;
	DestinationDialog dialog(dest, this);
	if (dialog.exec() != QDialog::Accepted) {
		return;
	}
	MultistreamConfig config = manager->config();
	config.destinations.append(dialog.destination());
	manager->setConfig(config);
}

void MultistreamDock::editDestination(const QString &uid)
{
	MultistreamConfig config = manager->config();
	for (Destination &dest : config.destinations) {
		if (dest.uid != uid) {
			continue;
		}
		DestinationDialog dialog(dest, this);
		if (dialog.exec() != QDialog::Accepted) {
			return;
		}
		dest = dialog.destination();
		manager->setConfig(config);
		return;
	}
}

void MultistreamDock::removeDestination(const QString &uid)
{
	MultistreamConfig config = manager->config();
	for (int i = 0; i < config.destinations.size(); ++i) {
		if (config.destinations[i].uid != uid) {
			continue;
		}
		const auto answer = QMessageBox::question(
			this, text("Multistream.Dock.RemoveTitle"),
			text("Multistream.Dock.RemoveConfirm").arg(config.destinations[i].displayName()));
		if (answer != QMessageBox::Yes) {
			return;
		}
		config.destinations.removeAt(i);
		manager->setConfig(config);
		return;
	}
}

void MultistreamDock::setDestinationEnabled(const QString &uid, bool enabled)
{
	MultistreamConfig config = manager->config();
	for (Destination &dest : config.destinations) {
		if (dest.uid == uid) {
			dest.enabled = enabled;
		}
	}
	manager->setConfig(config);
}
