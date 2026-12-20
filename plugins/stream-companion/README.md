# Stream Companion

Plugin maison du fork : chat multi-plateformes, commandes de chat et alertes de stream directement dans OBS, sans navigateur ni service tiers.

## Fonctionnalités

- **Dock « Chat » unifié** (menu Docks) : Twitch, YouTube et Kick dans un seul fil, avec une pastille par plateforme (TW / YT / KICK), les badges MOD/VIP/SUB et l'état de chaque connexion. Tu envoies vers « Toutes » ou vers une plateforme précise. Le bouton ⚡ teste les alertes, ⚙ ouvre les réglages.
- **Comptes** (Outils → Chat et alertes… → Comptes) : chaque plateforme s'active ou se désactive indépendamment, avec « Se connecter » en OAuth.
  - Twitch : Device Code Flow (pas de secret), scopes chat + clé de stream + follows/subs/bits.
  - YouTube : OAuth Google « application de bureau » + PKCE, redirection locale.
  - Kick : OAuth 2.1 + PKCE, redirection locale.
- **Commandes de chat** configurables : déclencheur, réponse, rôle minimum, délai (compté par plateforme). Variables `{user}`, `{args}`, `{channel}`, `{platform}`, `{uptime}`, `{count}`, `{commands}`. La réponse part sur la plateforme où la commande a été tapée ; une réponse ne déclenche jamais une autre commande.
- **Source « Alertes de stream »** : cartes animées pour follows, subs, subs offerts, raids, bits et dons (Super Chat).

## Ce que chaque plateforme remonte

| | Chat | Envoi | Follows | Subs / membres | Dons offerts | Raids | Bits / dons |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Twitch | IRC | IRC | EventSub (sa propre chaîne) | IRC | IRC | IRC | IRC (bits) |
| YouTube | API Data v3 | API | — | nouveaux membres, paliers | dons de membres | — | Super Chat / Sticker |
| Kick | Pusher (non officiel) | API officielle | Pusher | Pusher | Pusher | Pusher (host) | — |

## Partage des comptes avec d'autres plugins

Les jetons sont exposés via le proc handler global de libobs (utilisé par le plugin multistream) :

```
stream_companion_get_account(in string platform, out string access_token,
    out string login, out string user_id, out string client_id, out bool connected)
```

`platform` vaut `twitch`, `youtube` ou `kick`.

## À configurer

Chaque plateforme demande une **application développeur** :

- Twitch : https://dev.twitch.tv/console → « Public » client, Device Code Flow activé. Client ID seulement.
- YouTube : Google Cloud → API YouTube Data v3 activée → identifiants OAuth « Application de bureau ». Client ID + secret.
- Kick : https://kick.com/settings/developer → URL de redirection `http://localhost:38913/callback`. Client ID + secret.

Les identifiants se saisissent dans Réglages → Comptes → Applications développeur, ou à la compilation :
`-DSTREAM_COMPANION_TWITCH_CLIENT_ID=… -DSTREAM_COMPANION_YOUTUBE_CLIENT_ID=… -DSTREAM_COMPANION_YOUTUBE_CLIENT_SECRET=… -DSTREAM_COMPANION_KICK_CLIENT_ID=… -DSTREAM_COMPANION_KICK_CLIENT_SECRET=…`

## Limites connues

- **TikTok** : pas d'API officielle de chat en direct, reporté.
- **Quota YouTube** : 10 000 unités/jour par défaut, une lecture du chat coûte 5 unités (sondage toutes les 5 s minimum ≈ 3 h de live). Demander une hausse de quota à Google pour de longs lives.
- **Kick** : la lecture passe par le WebSocket Pusher public de kick.com et l'API du site pour trouver la chatroom (peut être bloquée par Cloudflare → saisie manuelle de l'ID). Noms d'évènements non documentés.
- **Jetons** stockés en clair (droits 600 hors Windows) dans `plugin_config/stream-companion/accounts.json`. À déplacer vers le trousseau du système.
- Pas de son sur les alertes pour l'instant.

## Fichiers

| Fichier | Rôle |
| --- | --- |
| `src/stream-companion.cpp` | Chargement du module, orchestration des plateformes |
| `src/accounts.cpp` | Comptes OAuth, rafraîchissement des jetons, proc handler |
| `src/chat-platform.hpp` | Interface commune des clients de chat |
| `src/twitch-chat-client.cpp` | Twitch : IRC + EventSub (follows) |
| `src/youtube-chat-client.cpp` | YouTube : API Data v3 |
| `src/kick-chat-client.cpp` | Kick : Pusher + API officielle |
| `src/websocket-client.cpp` | Client WebSocket minimal (Qt WebSockets absent des dépendances d'OBS) |
| `src/http-util.cpp` | Aides HTTP (QNetworkAccessManager) |
| `src/chat-commands.cpp` | Moteur de commandes |
| `src/chat-dock.cpp` | Dock de chat |
| `src/settings-dialog.cpp` | Fenêtre de réglages |
| `src/alerts-source.cpp` | Source OBS « Alertes » (animation, rendu GPU) |
| `src/alert-renderer.cpp` | Dessin des cartes d'alerte (QPainter) |
| `data/alerts.effect` | Shader de fondu |
