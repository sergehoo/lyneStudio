import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:wakelock_plus/wakelock_plus.dart';

import '../data/device_probe.dart';
import '../data/regie_link.dart';
import '../data/thermal.dart';
import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';
import 'srt_stream_engine.dart';
import 'stream_engine.dart';
import 'webrtc_stream_engine.dart';

/// La diffusion vue par l'écran : le moteur choisi selon le profil, le canal de la régie (tally, ordres, télémétrie),
/// la batterie et l'état thermique. L'écran reste allumé tant qu'elle est ouverte.
class StreamEngineService extends ChangeNotifier {
  StreamEngineService(this.config, {StreamEngine? engine, RegieLink? regie, DeviceProbe? probe, ThermalProbe? thermal})
      : engine = engine ?? engineFor(config),
        _regie = regie ?? RegieLink(config),
        _probe = probe ?? DeviceProbe(),
        _thermal = thermal ?? ThermalProbe();

  /// Un seul moteur aujourd'hui : WebRTC publié en WHIP (réseau local et Internet). Un moteur SRT natif s'ajoutera ici.
  /// SRT natif quand la régie le donne (Android, mode local) ; WebRTC/WHIP sinon.
  static StreamEngine engineFor(LyneConfig config) =>
      config.ingest is SrtIngest ? SrtStreamEngine(config) : WebRtcStreamEngine(config);

  final LyneConfig config;
  final StreamEngine engine;
  final RegieLink _regie;
  final DeviceProbe _probe;
  final ThermalProbe _thermal;

  TallyState tally = TallyState.off;
  String? unpairedReason; // la régie a retiré ce téléphone
  bool regieConnected = false;
  Telemetry telemetry = const Telemetry();
  final _subscriptions = <StreamSubscription<dynamic>>[];
  Timer? _beat;
  int _seconds = 0;

  StreamStatus get status => engine.status.value;
  String? get message => engine.message.value;

  Future<void> open() async {
    await WakelockPlus.enable();
    engine.status.addListener(notifyListeners);
    engine.message.addListener(notifyListeners);
    _subscriptions
      ..add(engine.diagnostics.listen(_regie.sendLog))
      ..add(engine.telemetry.listen((t) {
        telemetry = Telemetry(
          bitrateKbps: t.bitrateKbps,
          fps: t.fps,
          packetLossPercent: t.packetLossPercent,
          audioDb: t.audioDb,
          battery: telemetry.battery,
          charging: telemetry.charging,
          thermal: telemetry.thermal,
        );
        notifyListeners();
      }))
      ..add(_regie.tally.listen((state) {
        tally = state;
        notifyListeners();
      }))
      ..add(_regie.access.listen((welcome) {
        try {
          final refreshed = config.withAccess(welcome);
          engine.updateAccess(refreshed);
        } on Object {
          // accès illisibles : on garde les précédents
        }
      }))
      ..add(_regie.unpaired.listen((reason) {
        unpairedReason = reason;
        unawaited(engine.stopLive());
        notifyListeners();
      }))
      ..add(_regie.connected.listen((up) {
        regieConnected = up;
        notifyListeners();
      }))
      // La régie peut lancer ou arrêter la diffusion à distance.
      ..add(_regie.commands.listen((action) {
        if (action == 'start') unawaited(goLive());
        if (action == 'stop') unawaited(stopLive());
      }));
    _regie.start();
    // Chaque seconde : télémétrie vers la régie ; toutes les 10 s : batterie et état thermique.
    _beat = Timer.periodic(const Duration(seconds: 1), (_) => _heartbeat());
    await _refreshPower();
    await engine.prepare();
  }

  Future<void> _refreshPower() async {
    try {
      final power = await _probe.battery();
      telemetry = telemetry.copyWith(battery: power.level, charging: power.charging, thermal: await _thermal.state());
      notifyListeners();
    } on Object {
      // sans mesure : les champs restent vides
    }
  }

  void _heartbeat() {
    _seconds++;
    if (_seconds % 10 == 0) unawaited(_refreshPower());
    _regie.sendTelemetry(telemetry, status);
  }

  Future<void> goLive() => engine.goLive();
  Future<void> stopLive() => engine.stopLive();

  @override
  Future<void> dispose() async {
    _beat?.cancel();
    for (final subscription in _subscriptions) {
      await subscription.cancel();
    }
    engine.status.removeListener(notifyListeners);
    engine.message.removeListener(notifyListeners);
    await engine.dispose();
    await _regie.dispose();
    await WakelockPlus.disable();
    super.dispose();
  }
}
