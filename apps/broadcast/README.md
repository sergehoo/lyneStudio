# Lyne Broadcast

Application mobile (Flutter, iOS et Android) qui fait d'un téléphone une caméra sans fil de la régie Lyne : appairage par
QR code, diffusion WebRTC publiée en WHIP vers la passerelle de la régie (MediaMTX), tally et télémétrie par un canal de
contrôle. Architecture et protocole : [docs/broadcast/protocole-appairage.md](../../docs/broadcast/protocole-appairage.md).

**État (16 décembre 2026)** : appairage par QR, canal de contrôle et passerelle vidéo faits des deux côtés (régie :
`BroadcastHub`, `BroadcastGateway`) ; `flutter analyze` sans remarque, essais unitaires passés ; côté régie, un téléphone
simulé publie et Lyne le reçoit. **L'application n'est pas encore compilée pour un téléphone ni essayée sur un vrai
appareil.**

```
lib/
  main.dart                         profil appairé → diffusion ; sinon → scan
  domain/lyne_config.dart           QR de la régie, accès accordés, profil vidéo (contrôles et refus en clair)
  domain/broadcast_state.dart       états, tally, télémétrie, attentes de reconnexion
  data/pairing_service.dart         lecture du QR, appairage sur le canal sécurisé (clé de la régie épinglée)
  data/device_probe.dart            appareil, batterie, réseau, caméras (pour la poignée de main)
  data/regie_link.dart              canal de contrôle : reconnexion avec le jeton, tally et ordres reçus, télémétrie envoyée
  data/config_store.dart            profil gardé sur le téléphone
  data/thermal.dart                 état thermique du système (module natif iOS/Android)
  streaming/stream_engine.dart      interface d'un moteur de diffusion et des réglages caméra
  streaming/webrtc_stream_engine.dart  WebRTC + WHIP, reconnexion, mesures, caméra
  streaming/whip_client.dart        publication WHIP
  streaming/sdp_tools.dart          H.264 imposé, débit plafonné
  streaming/stream_engine_service.dart  diffusion vue par l'écran (moteur, régie, batterie, écran allumé)
  ui/scan_screen.dart               scanner plein écran, confirmation, saisie à la main
  ui/broadcast_screen.dart          aperçu, tally, état, mesures, VU-mètre, commandes
  ui/widgets/hud.dart
```

Compiler et essayer (télécharge les paquets depuis pub.dev) :

```bash
flutter pub get
flutter analyze
flutter test
```

iOS : Flutter 3.41 utilise encore CocoaPods par défaut pour les modules ; sans CocoaPods, activer Swift Package Manager
(`flutter config --enable-swift-package-manager`). Il faut une équipe de signature Apple pour installer sur un iPhone.
