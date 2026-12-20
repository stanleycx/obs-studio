#pragma once

#include "companion-types.hpp"

/* Source « Alertes » : affiche les notifications de stream (follow, sub,
 * raid, bits…) sous forme de cartes animées. Plusieurs sources peuvent
 * coexister (une par scène, styles différents). */
void RegisterAlertsSource();

/* Envoie une alerte à toutes les sources « Alertes » existantes.
 * À appeler depuis le thread de l'interface. */
void BroadcastAlert(const StreamAlert &alert);
