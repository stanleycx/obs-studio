#pragma once

#include "companion-types.hpp"

#include <QColor>
#include <QImage>
#include <QString>

struct AlertStyle {
	int width = 560;
	int height = 132;
	QColor accent = QColor(0x8b, 0x5c, 0xf6);
	int backgroundOpacity = 92; /* % */
	QString fontFamily;         /* vide = police système */
};

/* Dessine la « carte » d'une alerte dans une image ARGB32 prémultipliée
 * (= BGRA prémultiplié en mémoire, directement chargeable en texture).
 * À appeler depuis le thread de l'interface (QFont/QPainter). */
namespace AlertRenderer {
QImage render(const StreamAlert &alert, const AlertStyle &style);
QString titleFor(AlertType type);
StreamAlert sampleAlert(AlertType type);
} // namespace AlertRenderer
