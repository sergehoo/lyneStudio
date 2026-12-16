import 'package:flutter/foundation.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';

import '../domain/broadcast_state.dart';

/// Les réglages de caméra que l'application peut vraiment tenir (voir les limites dans docs/broadcast).
abstract class CameraControls {
  Future<List<MediaDeviceInfo>> lenses();
  String? get currentLens;
  Future<void> selectLens(String deviceId);
  Future<void> setZoom(double level);
  Future<void> focusAt(double x, double y); // point de l'image, de 0 à 1
  Future<void> setLocked(bool locked); // verrouillage mise au point + exposition
  Future<bool> hasTorch();
  Future<void> setTorch(bool on);
  bool get muted;
  void setMuted(bool muted);
}

/// Un moteur de diffusion : capture, liaison vers la régie, reconnexion, mesures. WebRTC/WHIP aujourd'hui ; un moteur
/// SRT natif pourra s'y ajouter sans toucher à l'interface.
abstract class StreamEngine {
  ValueListenable<StreamStatus> get status;
  ValueListenable<String?> get message; // la raison, en clair (erreur, reconnexion)
  ValueListenable<MediaStream?> get preview; // l'image de la caméra, pour l'aperçu plein écran
  Stream<Telemetry> get telemetry; // une mesure par seconde pendant la diffusion
  CameraControls get camera;

  Future<void> prepare(); // ouvre caméra et micro (demande l'autorisation au système)
  void updateAccess(Uri? whipUrl, String authorization); // la régie redonne la passerelle et l'accès
  Future<void> goLive();
  Future<void> stopLive();
  Future<void> dispose();
}
