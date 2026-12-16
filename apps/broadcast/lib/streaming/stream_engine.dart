import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';

import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';

/// Les réglages de caméra que l'application peut vraiment tenir (voir les limites dans docs/broadcast).
/// Un objectif de la caméra, quel que soit le moteur.
class CameraLens {
  const CameraLens(this.id, this.label);
  final String id;
  final String label;
}

abstract class CameraControls {
  Future<List<CameraLens>> lenses();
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

/// Un moteur de diffusion : capture, liaison vers la régie, reconnexion, mesures. SRT natif sur Android en mode local
/// (débit fixe, comme Larix) ; WebRTC/WHIP sinon (passerelle de la régie).
abstract class StreamEngine {
  ValueListenable<StreamStatus> get status;
  ValueListenable<String?> get message; // la raison, en clair (erreur, reconnexion)
  Widget buildPreview(); // l'image de la caméra, pour l'aperçu plein écran
  Stream<Telemetry> get telemetry; // une mesure par seconde pendant la diffusion
  Stream<String> get diagnostics; // étapes et erreurs du moteur, envoyées au journal de la régie
  CameraControls get camera;

  Future<void> prepare(); // ouvre caméra et micro (demande l'autorisation au système)
  void updateAccess(LyneConfig config); // la régie redonne ses accès (à chaque reconnexion)
  Future<void> goLive();
  Future<void> stopLive();
  Future<void> dispose();
}
