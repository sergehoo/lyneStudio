import 'dart:async';

import 'package:flutter/foundation.dart';
import 'package:flutter/services.dart';
import 'package:flutter/widgets.dart';

import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';
import 'stream_engine.dart';

/// Diffusion SRT native (Android) : caméra et codeur H.264 matériels de StreamPack, débit fixe, envoi chiffré
/// directement vers la régie. Le chemin de Larix : l'image garde sa qualité sur un Wi-Fi local, là où WebRTC baisse
/// son débit au moindre signe d'encombrement. Le module natif est android/…/SrtCamera.kt.
class SrtStreamEngine implements StreamEngine, CameraControls {
  SrtStreamEngine(this._config) : _ingest = _config.ingest as SrtIngest {
    _events = const EventChannel('app.lyne.broadcast/srt/events').receiveBroadcastStream().listen(_onEvent, onError: (Object error) {});
  }

  static const _channel = MethodChannel('app.lyne.broadcast/srt');

  LyneConfig _config;
  SrtIngest _ingest;
  late final StreamSubscription<dynamic> _events;
  final _status = ValueNotifier(StreamStatus.idle);
  final _message = ValueNotifier<String?>(null);
  final _telemetry = StreamController<Telemetry>.broadcast();
  final _reconnect = ReconnectPolicy();
  Timer? _beat;
  Timer? _retry;
  bool _wantLive = false;
  bool _muted = false;
  String? _lens;

  VideoProfile get _profile => _config.videoProfile;

  @override
  ValueListenable<StreamStatus> get status => _status;
  @override
  ValueListenable<String?> get message => _message;
  @override
  Stream<Telemetry> get telemetry => _telemetry.stream;
  @override
  CameraControls get camera => this;

  @override
  Widget buildPreview() => const AndroidView(viewType: 'app.lyne.broadcast/srt-preview', creationParamsCodec: StandardMessageCodec());

  @override
  Future<void> prepare() async {
    final allowed = await _channel.invokeMethod<bool>('permissions') ?? false;
    if (!allowed) {
      _fail('Autorisez la caméra et le micro pour Lyne Broadcast (Réglages du téléphone).');
      throw StateError('autorisations refusées');
    }
    await _channel.invokeMethod('prepare', {
      'width': _profile.width,
      'height': _profile.height,
      'fps': _profile.fps,
      'bitrateKbps': _profile.bitrateKbps,
      'lens': _lens,
    });
    if (!_config.audioEnabled) setMuted(true);
  }

  @override
  void updateAccess(LyneConfig config) {
    _config = config;
    if (config.ingest is SrtIngest) _ingest = config.ingest as SrtIngest;
  }

  @override
  Future<void> goLive() async {
    _wantLive = true;
    _retry?.cancel();
    _status.value = StreamStatus.connecting;
    _message.value = null;
    try {
      await _channel.invokeMethod('start', {
        'host': _ingest.host,
        'port': _ingest.port,
        'passphrase': _ingest.passphrase,
        'latencyMs': _ingest.latencyMs,
      });
      _reconnect.reset();
      _status.value = StreamStatus.live;
      _startBeat();
    } on PlatformException catch (error) {
      _scheduleRetry('Régie injoignable en SRT (${error.message ?? error.code}).');
    }
  }

  @override
  Future<void> stopLive() async {
    _wantLive = false;
    _retry?.cancel();
    _beat?.cancel();
    try {
      await _channel.invokeMethod('stop');
    } on PlatformException {
      // déjà arrêtée
    }
    _status.value = StreamStatus.idle;
    _message.value = null;
  }

  @override
  Future<void> dispose() async {
    await stopLive();
    await _events.cancel();
    try {
      await _channel.invokeMethod('release');
    } on PlatformException {
      // rien à libérer
    }
    await _telemetry.close();
  }

  // Une coupure (Wi-Fi perdu, régie fermée) : on reprend seul, avec des attentes croissantes.
  void _scheduleRetry(String why) {
    if (!_wantLive) return;
    _beat?.cancel();
    _status.value = StreamStatus.reconnecting;
    _message.value = why;
    _retry?.cancel();
    _retry = Timer(_reconnect.next(), () async {
      if (!_wantLive) return;
      try {
        await _channel.invokeMethod('stop');
      } on PlatformException {
        // rien à arrêter
      }
      await goLive();
    });
  }

  void _fail(String why) {
    _wantLive = false;
    _beat?.cancel();
    _status.value = StreamStatus.error;
    _message.value = why;
  }

  void _onEvent(dynamic event) {
    if (event is! Map) return;
    switch (event['type']) {
      case 'streaming':
        if (event['on'] == false && _wantLive && _status.value == StreamStatus.live) _scheduleRetry('Liaison SRT coupée : reprise…');
      case 'error':
        if (_wantLive) _scheduleRetry('Liaison SRT : ${event['message']}');
    }
  }

  // Le débit est fixe (réglé par la régie) : la télémétrie le donne, avec la cadence demandée.
  void _startBeat() {
    _beat?.cancel();
    _beat = Timer.periodic(const Duration(seconds: 1), (_) {
      if (_status.value == StreamStatus.live && !_telemetry.isClosed) {
        _telemetry.add(Telemetry(bitrateKbps: _profile.bitrateKbps.toDouble(), fps: _profile.fps.toDouble()));
      }
    });
  }

  // --- Réglages de la caméra --------------------------------------------------------------------------------------

  @override
  Future<List<CameraLens>> lenses() async {
    final list = await _channel.invokeListMethod<Map<dynamic, dynamic>>('lenses') ?? const [];
    return list.map((m) => CameraLens(m['id'] as String, m['label'] as String)).toList();
  }

  @override
  String? get currentLens => _lens;

  @override
  Future<void> selectLens(String deviceId) async {
    await _channel.invokeMethod('selectLens', {'id': deviceId});
    _lens = deviceId;
  }

  @override
  Future<void> setZoom(double level) => _channel.invokeMethod('zoom', {'level': level});

  @override
  Future<void> focusAt(double x, double y) => _channel.invokeMethod('focus', {'x': x, 'y': y});

  // StreamPack règle la mise au point et l'exposition au toucher ; le verrouillage n'est pas encore proposé.
  @override
  Future<void> setLocked(bool locked) async {}

  @override
  Future<bool> hasTorch() async => await _channel.invokeMethod<bool>('hasTorch') ?? false;

  @override
  Future<void> setTorch(bool on) => _channel.invokeMethod('torch', {'on': on});

  @override
  bool get muted => _muted;

  @override
  void setMuted(bool muted) {
    _muted = muted;
    unawaited(_channel.invokeMethod('mute', {'on': muted}));
  }
}
