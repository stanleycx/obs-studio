#pragma once

#include "platforms.hpp"

#include <QList>
#include <QString>

struct Destination {
	/* Identifiant stable (UUID) pour suivre la sortie associée. */
	QString uid;
	Platform platform = Platform::Custom;
	/* Nom libre affiché dans le dock ; vide = nom de la plateforme. */
	QString label;
	QString server;
	QString key;
	bool enabled = true;

	QString displayName() const;
	bool isComplete() const;
	bool sameConnection(const Destination &other) const;
};

struct MultistreamConfig {
	/* Interrupteur global : désactivé, seul le stream principal d'OBS part. */
	bool enabled = false;
	QList<Destination> destinations;
};

namespace MultistreamConfigStore {
MultistreamConfig load();
void save(const MultistreamConfig &config);
} // namespace MultistreamConfigStore
