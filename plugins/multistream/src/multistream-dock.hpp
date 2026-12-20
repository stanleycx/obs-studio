#pragma once

#include <QHash>
#include <QWidget>

class MultistreamManager;
class QCheckBox;
class QLabel;
class QVBoxLayout;

/* Dock « Multistream » : interrupteur global, liste des destinations et leur état. */
class MultistreamDock : public QWidget {
	Q_OBJECT

public:
	explicit MultistreamDock(MultistreamManager *manager, QWidget *parent = nullptr);

	void addDestination();

private:
	struct Row {
		QWidget *widget = nullptr;
		QLabel *dot = nullptr;
		QLabel *status = nullptr;
	};

	void rebuild();
	void refreshStatus();
	void editDestination(const QString &uid);
	void removeDestination(const QString &uid);
	void setDestinationEnabled(const QString &uid, bool enabled);

	MultistreamManager *manager;
	QCheckBox *enableToggle = nullptr;
	QLabel *summary = nullptr;
	QLabel *emptyLabel = nullptr;
	QVBoxLayout *listLayout = nullptr;
	QHash<QString, Row> rows;
};
