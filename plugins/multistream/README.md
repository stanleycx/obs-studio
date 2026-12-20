# Multistream

Plugin maison du fork : diffuse le même live vers plusieurs plateformes en même temps (YouTube, Twitch, Kick, TikTok, ou tout serveur RTMP), avec un interrupteur pour couper le multistream d'un clic.

## Utilisation

1. Menu **Docks → Multistream** (ou **Outils → Ajouter une destination de multistream…**).
2. **+ Ajouter une destination** : choisir la plateforme, puis l'URL du serveur et la clé de stream. Le bouton « Où trouver ma clé ? » ouvre la bonne page de la plateforme.
3. Cocher **Activer le multistream**. Au clic sur « Démarrer le streaming », OBS diffuse vers le stream principal (Paramètres → Stream) **et** vers chaque destination cochée.
4. Décocher l'interrupteur (même en plein live) coupe toutes les destinations supplémentaires ; le stream principal continue.

Chaque destination affiche son état (connexion, en direct avec débit et images perdues, reconnexion, erreur). Une destination peut être cochée ou décochée individuellement pendant le live.

## Fonctionnement

- Une sortie `rtmp_output` par destination, qui **réutilise les encodeurs du stream principal** : pas de charge CPU/GPU en plus, seulement la bande passante montante (débit × nombre de plateformes).
- YouTube (RTMPS) et Twitch (serveur « auto ») passent par le service `rtmp_common` d'OBS ; Kick, TikTok et RTMP personnalisé par `rtmp_custom`.
- Une destination qui a la même clé que le stream principal est ignorée (pas de double envoi).
- Reconnexion automatique : 20 essais espacés de 10 s.
- Config : `plugin_config/multistream/multistream.json` (les clés y sont en clair, comme dans `service.json` d'OBS).

## Connexion des comptes

Le bouton **Récupérer depuis mon compte** remplit l'URL et la clé à partir d'un compte connecté dans le plugin **Stream Companion** (chat et alertes), via le proc libobs `stream_companion_get_account`. Plateformes : Twitch (`channel:read:stream_key`), YouTube (`youtube.readonly`), Kick (`streamkey:read`). Si Stream Companion est absent ou le compte non connecté, la saisie manuelle reste possible. TikTok n'a pas d'API publique pour la clé : saisie manuelle.

## Hypothèses et limites de la v1

- Le stream principal d'OBS reste la plateforme « maîtresse » : le multistream s'ajoute à lui, il ne le remplace pas.
- Même image et même débit pour toutes les plateformes. Pas encore de sortie verticale dédiée pour TikTok ni de débit propre par plateforme (il faudrait des encodeurs séparés).
- Si « Diffusion améliorée » (multipiste) est active, la piste vidéo n° 0 est réutilisée.
- Kick : champs de réponse de `GET /public/v1/channels` à confirmer une fois l'OAuth Kick branché.
