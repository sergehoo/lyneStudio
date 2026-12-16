# Lyne Broadcast — architecture et protocole d'appairage (version 1)

Lyne Broadcast fait d'un téléphone une caméra sans fil de la régie Lyne. Côté téléphone : `apps/broadcast` (Flutter).
Côté régie : `BroadcastHub` dans Lyne Studio (`apps/studio/src/control`).

**État (16 décembre 2026)** : appairage par QR, canal de contrôle (tally, télémétrie, ordres) et passerelle vidéo faits
et essayés : `tst_broadcast_hub` (téléphone simulé qui vérifie l'empreinte), `tst_broadcast_gateway` (un téléphone simulé
par ffmpeg publie en WHIP https avec son accès, Lyne le relit en SRT ; un mauvais accès ne passe pas ; un deuxième
téléphone appairé pendant que la passerelle tourne), parcours de clics (appairage dans la vraie application, passerelle
démarrée, caméra proposée en Piste 1, retrait confirmé) ; application : `flutter analyze`, essais unitaires. **L'application
n'est pas encore installée sur un vrai téléphone** : rien n'est annoncé compatible avant cet essai.

## 1. Choix de transmission

| Besoin | Choix | Pourquoi |
| --- | --- | --- |
| Réseau local et Internet | **WebRTC publié en WHIP** (`flutter_webrtc`, MIT) | Un seul moteur pour les deux cas ; latence de 200 à 500 ms attendue (non mesurée) ; changement de réseau géré par ICE ; paquet Flutter mûr et maintenu |
| Réception côté régie | **MediaMTX** v1.22.1 (MIT, un seul exécutable, installé par `tools/fetch-mediamtx.sh`, empreinte officielle vérifiée), lancé et configuré par Lyne | Reçoit le WHIP en **https** (port 8889, médias en UDP 8189) et le redonne en **SRT** (port 8890, boucle locale seulement), que Lyne sait déjà lire |
| Lecture dans Lyne | SRT en mode *caller* : `srt://127.0.0.1:8890?streamid=read:<chemin>` | Le récepteur SRT de Lyne (R7), qui va chercher le flux au lieu de l'attendre |
| RTSP depuis le téléphone | **Non retenu** | Aucun paquet Flutter maintenu ne publie en RTSP, et la construction FFmpeg de Lyne ne lit pas le RTSP |
| **SRT direct téléphone → Lyne (Android, réseau local)** | **Retenu depuis l'essai réel** : StreamPack 3.1.1 (Apache-2.0, srtdroid/libsrt MPL-2.0), codeur H.264 High matériel, **débit fixe** fixé par la régie | Essai réel du 16 décembre 2026 (Samsung Galaxy S10+) : en WebRTC le débit tombait de 2 à 0,25 Mbit/s (WebRTC réduit son débit au moindre encombrement) ; un iPhone avec Larix en SRT restait net. La régie écoute le téléphone directement, comme Larix ; image chiffrée par le mot de passe SRT du téléphone |

Vidéo **H.264** imposée (MediaMTX ne redonne pas VP8/VP9 en SRT) ; audio Opus.

## 2. Sécurité

- **La régie a sa propre clé pour Lyne Broadcast**, créée au premier usage par l'`openssl` du système et gardée avec la
  bibliothèque (`broadcast-tls/`, clé lisible par l'utilisateur seul). Le QR, scanné dans la salle, en porte l'empreinte
  SHA-256 ; l'application refuse toute autre clé. C'est l'option B de la décision 0001 (client natif qui épingle la clé du
  poste), appliquée par la décision 0003. Aucune liaison en clair, aucune consigne « ignorer l'avertissement ».
- **Le QR ne contient aucun mot de passe durable** : un jeton d'appairage à usage unique, valable 10 minutes.
- **Chaque téléphone a ses propres accès** : un jeton de contrôle (la régie n'en garde que l'empreinte SHA-256, comparée en
  temps constant) et un accès à la passerelle vidéo, limité à son chemin. Retirer un téléphone de la régie lui coupe tout.
- **La passerelle sert le WHIP en https avec la même clé** : le téléphone y vérifie la même empreinte, ses accès ne passent
  jamais en clair (l'application refuse une adresse en http) ; l'image elle-même est chiffrée par WebRTC (DTLS-SRTP). Sans
  clé, la passerelle ne démarre pas. RTSP, RTMP, HLS, l'API et les métriques de MediaMTX sont coupés ; la relecture SRT
  n'écoute que sur 127.0.0.1.

## 3. Contenu du QR code

Un lien court (le générateur de QR de la régie va jusqu'à 180 octets) :

```
lynebroadcast://pair?h=10.20.1.46:9443&t=<jeton, 22 caractères>&f=<empreinte SHA-256 de la clé, base64url>
```

`h` : adresse du poste sur le réseau local et port d'écoute (9443) ; `t` : jeton d'appairage ; `f` : empreinte. Le
téléphone se connecte à `wss://h/broadcast`. Le nom de caméra et le profil viennent de la régie à l'appairage.

## 4. Canal unique (WebSocket sécurisé `wss://<h>/broadcast`)

Appairage et contrôle passent par la même connexion. Messages JSON :

| Sens | Message |
| --- | --- |
| téléphone → régie | `{"type":"pair","v":1,"pairing_token":"…","device":{"name","model","os","app_version"},"battery":{"level","charging"},"network":{"type","local_ip"},"capabilities":{"cameras":[…],"max_resolution","codecs":["H264"]}}` |
| régie → téléphone | `{"type":"paired","v":1,"phone_id":"ph_…","name":"Caméra 3","slot":{"id","label"},"mode":"local","control_token":"…","ingest":{"protocol":"whip","whip_url":"https://10.20.1.46:8889/ph_…/whip","ice_servers":[]},"ingest_auth":"Bearer ph_…:…","video_profile":{"resolution":"1080p","fps":30,"bitrate_kbps":4500,"codec":"H264"},"audio":{"enabled":true}}` |
| téléphone → régie | à chaque reconnexion : `{"type":"hello","phone_id":"ph_…","control_token":"…","app_version":"0.1.0"}` |
| régie → téléphone | `{"type":"welcome","name":"Caméra 3","ingest":{…},"ingest_auth":"…"}` (la passerelle a pu démarrer depuis) |
| régie → téléphone | `{"type":"refused","code":401,"reason":"…"}` puis fermeture : QR expiré ou déjà servi, téléphone retiré ; `426` version ; `409` trop de téléphones |
| téléphone → régie | `{"type":"telemetry","state":"live","bitrate_kbps":4210,"fps":29.8,"packet_loss":0.4,"audio_db":-18.5,"battery":81,"charging":false,"thermal":"nominal"}` chaque seconde |
| régie → téléphone | `{"type":"tally","state":"program"}` (à l'antenne), `"preview"`, `"off"` : seulement quand il change |
| régie → téléphone | `{"type":"command","action":"start"}` / `"stop"` |
| téléphone → régie | `{"type":"log","message":"…"}` : étapes et erreurs du moteur (« caméra ouverte », « liaison SRT ouverte », mesures du lien toutes les 10 s, plantage précédent), écrites au journal de la régie — 300 caractères, une ligne, 30 par minute au plus ; gardées (20) tant que la liaison manque |

Téléphone qui annonce `"protocols": ["srt", …]` dans `pair` (Lyne Broadcast sur Android) : `"ingest": {"protocol": "srt", "srt_url": "srt://10.20.1.46:9100", "passphrase": "…", "latency_ms": 200}`, sans `ingest_auth` ; un port (9100 à 9199) et un mot de passe propres à ce téléphone, gardés avec la bibliothèque ; l'application refuse un mot de passe absent ou invalide. Les autres (iPhone) gardent le WHIP par la passerelle.
`whip_url` vide : la passerelle n'est pas prête ; le téléphone le dit au lieu de diffuser. Le tally est l'état réel de la
source dans les scènes LIVE et PREVIEW de la régie (base ou incrustation), jamais une supposition du téléphone. Une
connexion qui ne se présente pas en 10 s est fermée ; au plus 16 téléphones.

## 5. Côté régie

- **Passerelle** (`BroadcastGateway`) : démarrée au premier téléphone appairé, arrêtée quand il n'en reste aucun ; sa
  configuration (`<bibliothèque>/broadcast-gateway/mediamtx.yml`, lisible par l'utilisateur seul) est réécrite à chaque
  appairage ou retrait, et MediaMTX la relit sans redémarrer. Arrêt inattendu : la raison au journal, relance après 2 s.
- **Caméras** : chaque téléphone appairé est proposé dans la Piste 1 comme une caméra (source `lb-<id>`), en base ou en
  incrustation, toujours sous le texte ; grisé avec sa raison tant qu'il ne diffuse pas.
- **Reste** : la télémétrie (débit, batterie) sur la carte de la Piste 1 ; le mode Internet (TURN, certificat public).

## 6. Limites connues (honnêtes)

- Réglages manuels ISO et balance des blancs : **non proposés**, `flutter_webrtc` ne les expose pas.
- Choix du micro : celui du système ; pas de gain réglable.
- Température : l'état thermique du système, pas une valeur en degrés.
- Rien n'est annoncé compatible avant un essai réel sur un téléphone.
