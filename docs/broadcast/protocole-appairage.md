# Lyne Broadcast — architecture et protocole d'appairage (version 1)

Lyne Broadcast fait d'un téléphone une caméra sans fil de la régie Lyne. Ce document fixe l'architecture et les messages
échangés ; le code de l'application est dans `apps/broadcast`. **État : spécification et code de l'application ; le côté
régie (QR, poignée de main, canal de contrôle, passerelle) reste à faire dans Lyne Studio. Rien n'est essayé de bout en bout.**

## 1. Choix de transmission

| Besoin | Choix | Pourquoi |
| --- | --- | --- |
| Réseau local et Internet | **WebRTC publié en WHIP** (`flutter_webrtc` 1.8, MIT) | Un seul moteur pour les deux cas ; latence de 200 à 500 ms ; reconnexion et changement de réseau gérés par ICE ; paquet Flutter mûr et maintenu |
| Réception côté régie | **MediaMTX** (MIT, un seul exécutable) | Reçoit le WHIP (port 8889, médias en UDP 8189) et le redonne en **SRT** (port 8890), que Lyne sait déjà lire |
| Lecture dans Lyne | SRT en mode *caller* : `srt://127.0.0.1:8890?streamid=read:<chemin>` | Réutilise le récepteur SRT de Lyne (R7) ; à ajouter : le mode *caller* et le `streamid` |
| RTSP depuis le téléphone | **Non retenu** | Aucun paquet Flutter maintenu ne publie en RTSP, et la construction FFmpeg de Lyne ne lit pas le RTSP. MediaMTX l'accepterait, mais il faudrait écrire un émetteur natif |
| SRT direct téléphone → Lyne | Possible aujourd'hui avec Larix ou Moblin | Lyne Broadcast pourra l'ajouter plus tard par un module natif (interface `StreamEngine` prévue pour) |

Codecs : vidéo **H.264** imposée (la réponse SDP est réordonnée pour la préférer), car MediaMTX ne redonne pas VP8/VP9 en
SRT ; audio Opus (relu en SRT par MediaMTX ; Lyne ne reprend pas encore le son).

## 2. Flux

```
Régie Lyne                                  Téléphone (Lyne Broadcast)
──────────                                  ──────────────────────────
« Ajouter un téléphone »
  → jeton d'appairage (usage unique, 10 min)
  → QR (charge utile §3)            ──scan──▶  analyse + vérifie (version, expiration, champs)
                                             poignée de main HTTPS (§4), certificat épinglé
  ◀──────────────────────────────────────── POST callback_url {appareil, batterie, réseau, caméras}
  enregistre la source, crée l'accès WHIP
  répond {phone_id, accès WHIP, canal de contrôle} ─▶ profil gardé sur le téléphone
                                             « EN DIRECT » : WHIP POST offre SDP → MediaMTX
  MediaMTX ◀════ WebRTC (H.264 + Opus) ═════ caméra + micro
  Lyne lit MediaMTX en SRT (caller)
  canal de contrôle (WebSocket, §5)  ◀──────▶ tally (régie → téléphone), télémétrie (téléphone → régie, 1/s)
```

## 3. Contenu du QR code

Le QR contient **soit** le JSON ci-dessous, **soit** un lien `lynebroadcast://pair?d=<JSON en base64url>` (que l'appareil
photo du téléphone ouvre si l'application est installée). Aucun mot de passe durable n'y figure : seulement un **jeton
d'appairage à usage unique**, qui expire. Les accès WHIP et au canal de contrôle sont donnés par la régie lors de la poignée
de main, au seul téléphone qui a présenté le jeton.

```json
{
  "v": 1,
  "type": "lyne-broadcast",
  "session_id": "s_7f3a9c",
  "camera_slot": { "id": "cam3", "label": "Caméra 3" },
  "mode": "local",
  "expires_at": "2026-12-16T12:10:00Z",
  "pairing_token": "pt_9d2c…",
  "callback_url": "https://10.20.1.46:8443/broadcast/handshake",
  "regie_fingerprint": "sha256:4f1c…",
  "ingest": {
    "protocol": "whip",
    "whip_url": "http://10.20.1.46:8889/cam3/whip",
    "ice_servers": [ { "urls": ["stun:stun.example.org:3478"] } ]
  },
  "video_profile": { "resolution": "1080p", "fps": 30, "bitrate_kbps": 4500, "codec": "H264" },
  "audio": { "enabled": true }
}
```

| Champ | Règle |
| --- | --- |
| `v` | 1 ; une autre valeur est refusée (« mettez à jour Lyne Broadcast ») |
| `type` | `lyne-broadcast` |
| `mode` | `local` (réseau local) ou `web` (Internet : `whip_url` public et serveurs TURN dans `ice_servers`) |
| `expires_at` | ISO 8601 ; un QR expiré est refusé |
| `callback_url` | `https://` (ou `http://` en mode local seulement) |
| `regie_fingerprint` | empreinte SHA-256 du certificat de la régie (certificat auto-signé sur le réseau local) ; facultative avec un certificat public |
| `video_profile.resolution` | `720p` ou `1080p` ; `fps` 24 à 60 ; `bitrate_kbps` 500 à 20 000 ; `codec` `H264` |

## 4. Poignée de main

`POST callback_url`, `Content-Type: application/json` :

```json
{
  "v": 1,
  "session_id": "s_7f3a9c",
  "camera_slot": "cam3",
  "pairing_token": "pt_9d2c…",
  "device": { "name": "iPhone", "model": "iPhone15,2", "os": "iOS 26.2", "app_version": "0.1.0" },
  "battery": { "level": 82, "charging": false },
  "network": { "type": "wifi", "local_ip": "10.20.1.77" },
  "capabilities": {
    "cameras": [ { "id": "1", "label": "Back Camera", "facing": "back" } ],
    "max_resolution": "1080p",
    "codecs": ["H264"]
  }
}
```

Réponse `200` :

```json
{
  "v": 1,
  "phone_id": "ph_51c2",
  "name": "Caméra 3",
  "ingest_auth": "Bearer cam3:7b1e…",
  "control_url": "wss://10.20.1.46:8443/broadcast/control",
  "control_token": "ct_a81f…"
}
```

`ingest_auth` est la valeur exacte de l'en-tête `Authorization` envoyé à MediaMTX (Basic ou Bearer « utilisateur:mot de
passe », selon sa documentation). Refus : `401` jeton inconnu, déjà utilisé ou expiré ; `409` emplacement déjà pris ; `426`
version non gérée. Le téléphone affiche la raison en clair.

## 5. Canal de contrôle (WebSocket)

Connexion à `control_url` avec `Authorization: Bearer <control_token>`, certificat épinglé. Messages JSON :

| Sens | Message |
| --- | --- |
| régie → téléphone | `{"type":"tally","state":"program"}` (à l'antenne), `"preview"` (dans PREVIEW), `"off"` |
| régie → téléphone | `{"type":"command","action":"start"}` / `"stop"` |
| régie → téléphone | `{"type":"profile","video_profile":{…}}` (nouveau profil, appliqué à la prochaine connexion) |
| téléphone → régie | `{"type":"hello","phone_id":"ph_51c2","app_version":"0.1.0"}` à la connexion |
| téléphone → régie | `{"type":"telemetry","state":"live","bitrate_kbps":4210,"fps":29.8,"packet_loss":0.4,"audio_db":-18.5,"battery":81,"charging":false,"thermal":"nominal"}` chaque seconde |

Le tally est l'état réel de la source dans la régie (scène LIVE ou PREVIEW, §R2), jamais une supposition du téléphone.

## 6. Côté régie (à faire dans Lyne Studio)

1. « Ajouter un téléphone » : jeton à usage unique, QR (et QR générique de téléchargement de l'application).
2. Point d'entrée HTTPS de poignée de main et WebSocket de contrôle (sur le serveur local existant, certificat auto-signé
   dont l'empreinte va dans le QR).
3. MediaMTX : lancé et configuré par Lyne (un chemin et un accès par téléphone), téléchargement à accepter.
4. Récepteur SRT en mode *caller* avec `streamid` (lecture depuis MediaMTX).
5. Tally : envoyer l'état de la source quand les scènes LIVE et PREVIEW changent ; afficher la télémétrie sur sa carte.

## 7. Limites connues (honnêtes)

- Réglages manuels ISO et balance des blancs : **non proposés**, `flutter_webrtc` ne les expose pas (il faudrait un module
  de capture natif). Sont proposés : changement d'objectif (selon ce que liste le système), zoom, mise au point et exposition
  au toucher, verrouillage AF/AE, torche, coupure du micro.
- Choix du micro : celui que le système choisit (un micro branché ou Bluetooth est pris automatiquement) ; pas de gain réglable.
- Température : l'état thermique du système (normal, modéré, sérieux, critique), pas une température en degrés.
- Rien n'est annoncé compatible avant un essai réel sur un téléphone.
