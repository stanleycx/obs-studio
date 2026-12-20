# Stream Companion

Plugin maison du fork : chat, commandes de chat et alertes de stream directement dans OBS, sans navigateur ni service tiers.

## Ce que fait cette première version

- **Dock « Chat »** (menu Docks) : chat Twitch en direct, envoi de messages, pastilles MOD/VIP/SUB, état de connexion, bouton ⚡ pour tester les alertes, bouton ⚙ pour les réglages.
- **Commandes de chat** configurables (Outils → Chat et alertes… → Commandes) : déclencheur, réponse, rôle minimum, délai. Variables `{user}`, `{args}`, `{channel}`, `{uptime}`, `{count}`, `{commands}`. Les modos ne sont pas soumis au délai et une réponse ne déclenche jamais une autre commande.
- **Source « Alertes de stream »** : cartes animées (glissé + zoom + fondu, barre de temps restant) pour subs, subs offerts, raids et bits. Réglages par source : taille, couleur d'accent, opacité, durée, police, types affichés, bouton « Tester ».

## Hypothèses de la v1 (à valider)

- **Twitch seulement**, via l'IRC de Twitch en TLS (`irc.chat.twitch.tv:6697`). YouTube et Kick viendront ensuite.
- **Authentification** : jeton OAuth collé à la main (droits `chat:read` + `chat:edit`). Sans jeton, lecture seule anonyme. Le jeton est stocké en clair dans `plugin_config/stream-companion/config.json`.
- **Follows** : non reçus pour l'instant (Twitch ne les envoie pas par le chat, il faut EventSub). Le bouton de test fonctionne déjà.
- Pas de son sur les alertes pour l'instant.

## Fichiers

| Fichier | Rôle |
| --- | --- |
| `src/stream-companion.cpp` | Chargement du module, orchestration |
| `src/twitch-chat-client.cpp` | Client IRC Twitch (tags, USERNOTICE, reconnexion) |
| `src/chat-commands.cpp` | Moteur de commandes |
| `src/chat-dock.cpp` | Dock de chat |
| `src/settings-dialog.cpp` | Fenêtre de réglages |
| `src/alerts-source.cpp` | Source OBS « Alertes » (animation, rendu GPU) |
| `src/alert-renderer.cpp` | Dessin des cartes d'alerte (QPainter) |
| `data/alerts.effect` | Shader de fondu |
