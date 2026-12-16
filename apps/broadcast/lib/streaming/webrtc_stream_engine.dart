import 'dart:async';
import 'dart:math';

import 'package:connectivity_plus/connectivity_plus.dart';
import 'package:flutter/foundation.dart';
import 'package:flutter/widgets.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';

import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';
import 'sdp_tools.dart';
import 'stream_engine.dart';
import 'whip_client.dart';

/// Diffusion WebRTC publiée en WHIP vers la passerelle de la régie (MediaMTX), en réseau local comme sur Internet.
/// Une liaison perdue (Wi-Fi coupé, passage Wi-Fi ↔ 4G/5G) est refaite seule, avec des attentes croissantes ; une
/// erreur qui ne se règle pas en réessayant (accès refusé) arrête la diffusion et le dit.
class WebRtcStreamEngine implements StreamEngine, CameraControls {
  WebRtcStreamEngine(this._config, {Connectivity? connectivity})
      : _connectivity = connectivity ?? Connectivity(),
        _whipUrl = _config.whipUrl,
        _whip = _config.whipUrl == null ? null : WhipClient(_config.whipUrl!, _config.grant.ingestAuth, fingerprint: _config.regieFingerprint);

  final LyneConfig _config;
  final Connectivity _connectivity;
  Uri? _whipUrl;
  WhipClient? _whip;

  final _status = ValueNotifier(StreamStatus.idle);
  final _message = ValueNotifier<String?>(null);
  final _preview = ValueNotifier<MediaStream?>(null);
  final _telemetry = StreamController<Telemetry>.broadcast();
  final _policy = ReconnectPolicy();

  MediaStream? _video;
  MediaStream? _audio;
  RTCPeerConnection? _pc;
  RTCRtpSender? _videoSender;
  Uri? _resource;
  bool _wantLive = false;
  int _generation = 0;
  Timer? _retry;
  Timer? _grace;
  Timer? _stats;
  StreamSubscription<List<ConnectivityResult>>? _network;
  String? _lens;
  bool _muted = false;
  num? _lastBytes;
  DateTime? _lastStatsAt;

  @override
  ValueListenable<StreamStatus> get status => _status;
  @override
  ValueListenable<String?> get message => _message;
  @override
  @override
  Widget buildPreview() => _WebRtcPreview(_preview);

  @override
  Stream<String> get diagnostics => const Stream.empty();
  @override
  Stream<Telemetry> get telemetry => _telemetry.stream;
  @override
  CameraControls get camera => this;

  VideoProfile get _profile => _config.videoProfile;

  Map<String, dynamic> _videoConstraints(String? deviceId) => {
        'audio': false,
        'video': {
          'mandatory': {'minWidth': '${_profile.width}', 'minHeight': '${_profile.height}', 'minFrameRate': '${_profile.fps}'},
          'facingMode': 'environment',
          'deviceId': ?deviceId,
          'optional': deviceId == null ? [] : [{'sourceId': deviceId}],
        },
      };

  /// Débit et cadence du codeur : plancher (l'image ne tombe pas à 320×180 au moindre ralentissement), plafond du
  /// profil, cadence du profil ; préférence équilibrée entre définition et cadence quand le réseau ne suit plus.
  Future<void> _tuneSender() async {
    final sender = _videoSender;
    if (sender == null) return;
    try {
      final parameters = sender.parameters;
      final encodings = parameters.encodings;
      if (encodings != null && encodings.isNotEmpty) {
        encodings.first
          ..maxBitrate = _profile.bitrateKbps * 1000
          ..minBitrate = (_profile.bitrateKbps * 0.4).round() * 1000
          ..maxFramerate = _profile.fps;
      }
      parameters.degradationPreference = RTCDegradationPreference.BALANCED;
      await sender.setParameters(parameters);
    } on Object catch (error) {
      debugPrint('Réglage du codeur refusé : $error');
    }
  }

  @override
  void updateAccess(LyneConfig config) {
    final whipUrl = config.whipUrl;
    final authorization = config.grant.ingestAuth;
    final changed = whipUrl != _whipUrl || _whip?.authorization != authorization;
    _whipUrl = whipUrl;
    _whip = whipUrl == null ? null : WhipClient(whipUrl, authorization, fingerprint: _config.regieFingerprint);
    // Une diffusion en attente de passerelle repart dès qu'elle est prête.
    if (changed && whipUrl != null && _status.value == StreamStatus.error && _wantLive == false && _message.value?.contains('passerelle') == true) {
      _message.value = null;
      _status.value = StreamStatus.idle;
    }
  }

  @override
  Future<void> prepare() async {
    if (_video != null) return;
    try {
      _video = await navigator.mediaDevices.getUserMedia(_videoConstraints(_lens));
      if (_config.audioEnabled) {
        _audio = await navigator.mediaDevices.getUserMedia({'audio': true, 'video': false});
        _audio!.getAudioTracks().forEach((t) => t.enabled = !_muted);
      }
      _preview.value = _video;
    } on Object {
      _status.value = StreamStatus.error;
      _message.value = 'Caméra ou micro refusés : autorisez-les dans Réglages › Lyne Broadcast.';
      rethrow;
    }
  }

  @override
  Future<void> goLive() async {
    if (_whip == null) {
      _fail("La passerelle vidéo de la régie n'est pas prête : démarrez-la dans Lyne Studio (Régie › Lyne Broadcast).");
      return;
    }
    _wantLive = true;
    _policy.reset();
    // Changement de réseau (Wi-Fi ↔ 4G/5G, autre point d'accès) : la liaison est refaite tout de suite.
    _network ??= _connectivity.onConnectivityChanged.listen((_) {
      if (_wantLive && _status.value != StreamStatus.idle) {
        _retry?.cancel();
        _retry = Timer(const Duration(milliseconds: 300), _connect);
      }
    });
    await _connect();
  }

  Future<void> _connect() async {
    if (!_wantLive) return;
    final generation = ++_generation;
    await _teardown();
    _status.value = _policy.attempt == 0 ? StreamStatus.connecting : StreamStatus.reconnecting;
    try {
      await prepare();
      final pc = await createPeerConnection({
        'iceServers': _config.iceServers.map((s) => s.toWebRtc()).toList(),
        'sdpSemantics': 'unified-plan',
        'bundlePolicy': 'max-bundle',
      });
      if (generation != _generation) {
        await pc.close();
        return;
      }
      _pc = pc;
      pc.onConnectionState = (state) => _onConnectionState(generation, state);
      for (final track in _video!.getVideoTracks()) {
        _videoSender = await pc.addTrack(track, _video!);
      }
      for (final track in _audio?.getAudioTracks() ?? const <MediaStreamTrack>[]) {
        await pc.addTrack(track, _audio!);
      }
      final offer = await pc.createOffer({});
      await pc.setLocalDescription(RTCSessionDescription(SdpTools.preferCodec(offer.sdp!, _profile.codec), offer.type));
      await _iceGathered(pc);
      final local = await pc.getLocalDescription();
      final published = await _whip!.publish(local!.sdp!);
      if (generation != _generation) return;
      _resource = published.resource;
      final answer = SdpTools.bitrateHints(SdpTools.capBitrate(published.answer, _profile.bitrateKbps), _profile.codec, _profile.bitrateKbps);
      await pc.setRemoteDescription(RTCSessionDescription(answer, 'answer'));
      await _tuneSender();
    } on WhipException catch (error) {
      if (generation != _generation) return;
      error.fatal ? _fail(error.message) : _scheduleRetry(error.message);
    } on Object catch (error) {
      if (generation != _generation || _status.value == StreamStatus.error) return;
      _scheduleRetry('Liaison impossible ($error)');
    }
  }

  /// Sans échange de candidats au fil de l'eau : on attend qu'ils soient tous rassemblés (bref sur un réseau local),
  /// au plus 2,5 s, puis on publie l'offre complète.
  Future<void> _iceGathered(RTCPeerConnection pc) {
    final done = Completer<void>();
    if (pc.iceGatheringState == RTCIceGatheringState.RTCIceGatheringStateComplete) return Future.value();
    pc.onIceGatheringState = (state) {
      if (state == RTCIceGatheringState.RTCIceGatheringStateComplete && !done.isCompleted) done.complete();
    };
    return done.future.timeout(const Duration(milliseconds: 2500), onTimeout: () {});
  }

  void _onConnectionState(int generation, RTCPeerConnectionState state) {
    if (generation != _generation || !_wantLive) return;
    switch (state) {
      case RTCPeerConnectionState.RTCPeerConnectionStateConnected:
        _grace?.cancel();
        _policy.reset();
        _status.value = StreamStatus.live;
        _message.value = null;
        _startStats();
      case RTCPeerConnectionState.RTCPeerConnectionStateDisconnected:
        // Micro-coupure Wi-Fi : ICE se rétablit souvent seul ; au-delà de 3 s, on refait la liaison.
        _grace?.cancel();
        _grace = Timer(const Duration(seconds: 3), () => _scheduleRetry('Liaison interrompue'));
      case RTCPeerConnectionState.RTCPeerConnectionStateFailed:
        _scheduleRetry('Liaison perdue');
      default:
        break;
    }
  }

  void _scheduleRetry(String reason) {
    if (!_wantLive) return;
    _retry?.cancel();
    final delay = _policy.next();
    _status.value = StreamStatus.reconnecting;
    _message.value = '$reason — nouvel essai dans ${(delay.inMilliseconds / 1000).toStringAsFixed(1)} s';
    _retry = Timer(delay, _connect);
  }

  void _fail(String reason) {
    _wantLive = false;
    _retry?.cancel();
    _status.value = StreamStatus.error;
    _message.value = reason;
    unawaited(_teardown());
  }

  Future<void> _teardown() async {
    _stats?.cancel();
    _grace?.cancel();
    _lastBytes = null;
    final resource = _resource;
    _resource = null;
    if (resource != null) unawaited(_whip?.stop(resource));
    final pc = _pc;
    _pc = null;
    _videoSender = null;
    await pc?.close();
  }

  // --- Mesures (une par seconde) -------------------------------------------------------------------------------

  void _startStats() {
    _stats?.cancel();
    _stats = Timer.periodic(const Duration(seconds: 1), (_) => _collect());
  }

  Future<void> _collect() async {
    final pc = _pc;
    if (pc == null) return;
    final List<StatsReport> reports;
    try {
      reports = await pc.getStats();
    } on Object {
      return;
    }
    num? bytes;
    num fps = 0;
    num lost = 0;
    num? audioLevel;
    for (final report in reports) {
      final values = report.values;
      final kind = values['kind'] ?? values['mediaType'];
      if (report.type == 'outbound-rtp' && kind == 'video') {
        bytes = (bytes ?? 0) + (values['bytesSent'] as num? ?? 0);
        fps = max(fps, values['framesPerSecond'] as num? ?? 0);
      } else if (report.type == 'remote-inbound-rtp' && kind == 'video') {
        lost = max(lost, values['fractionLost'] as num? ?? 0);
      } else if (report.type == 'media-source' && kind == 'audio') {
        audioLevel = values['audioLevel'] as num?;
      }
    }
    final now = DateTime.now();
    var kbps = 0.0;
    if (bytes != null && _lastBytes != null && _lastStatsAt != null) {
      final ms = now.difference(_lastStatsAt!).inMilliseconds;
      if (ms > 0) kbps = (bytes - _lastBytes!) * 8 / ms;
    }
    _lastBytes = bytes;
    _lastStatsAt = now;
    double? db;
    if (audioLevel != null && !_muted) db = audioLevel > 0 ? 20 * log(audioLevel.toDouble()) / ln10 : -90;
    if (!_telemetry.isClosed) {
      _telemetry.add(Telemetry(bitrateKbps: kbps, fps: fps.toDouble(), packetLossPercent: lost * 100, audioDb: db));
    }
  }

  // --- Caméra ------------------------------------------------------------------------------------------------

  MediaStreamTrack? get _videoTrack {
    final tracks = _video?.getVideoTracks();
    return tracks == null || tracks.isEmpty ? null : tracks.first;
  }

  @override
  Future<List<CameraLens>> lenses() async => (await navigator.mediaDevices.enumerateDevices())
      .where((d) => d.kind == 'videoinput')
      .map((d) => CameraLens(d.deviceId, d.label))
      .toList();

  @override
  String? get currentLens => _lens;

  /// Autre objectif : nouvelle capture, substituée dans la liaison en cours sans la refaire.
  @override
  Future<void> selectLens(String deviceId) async {
    final next = await navigator.mediaDevices.getUserMedia(_videoConstraints(deviceId));
    final track = next.getVideoTracks().first;
    await _videoSender?.replaceTrack(track);
    final previous = _video;
    _video = next;
    _lens = deviceId;
    _preview.value = next;
    for (final old in previous?.getTracks() ?? const <MediaStreamTrack>[]) {
      await old.stop();
    }
    await previous?.dispose();
  }

  @override
  Future<void> setZoom(double level) async {
    final track = _videoTrack;
    if (track != null) await Helper.setZoom(track, level);
  }

  @override
  Future<void> focusAt(double x, double y) async {
    final track = _videoTrack;
    if (track == null) return;
    await Helper.setFocusPoint(track, Point(x, y));
    await Helper.setExposurePoint(track, Point(x, y));
  }

  @override
  Future<void> setLocked(bool locked) async {
    final track = _videoTrack;
    if (track == null) return;
    await Helper.setFocusMode(track, locked ? CameraFocusMode.locked : CameraFocusMode.auto);
    await Helper.setExposureMode(track, locked ? CameraExposureMode.locked : CameraExposureMode.auto);
  }

  @override
  Future<bool> hasTorch() async => await _videoTrack?.hasTorch() ?? false;

  @override
  Future<void> setTorch(bool on) async => _videoTrack?.setTorch(on);

  @override
  bool get muted => _muted;

  @override
  void setMuted(bool muted) {
    _muted = muted;
    for (final track in _audio?.getAudioTracks() ?? const <MediaStreamTrack>[]) {
      track.enabled = !muted;
    }
  }

  @override
  Future<void> stopLive() async {
    _wantLive = false;
    _generation++;
    _retry?.cancel();
    await _teardown();
    _status.value = StreamStatus.idle;
    _message.value = null;
  }

  @override
  Future<void> dispose() async {
    await stopLive();
    await _network?.cancel();
    for (final stream in [_video, _audio]) {
      for (final track in stream?.getTracks() ?? const <MediaStreamTrack>[]) {
        await track.stop();
      }
      await stream?.dispose();
    }
    _preview.value = null;
    await _telemetry.close();
  }
}

/// L'aperçu WebRTC : le flux de la caméra dans un rendu natif, suivi quand l'objectif change.
class _WebRtcPreview extends StatefulWidget {
  const _WebRtcPreview(this.stream);
  final ValueListenable<MediaStream?> stream;

  @override
  State<_WebRtcPreview> createState() => _WebRtcPreviewState();
}

class _WebRtcPreviewState extends State<_WebRtcPreview> {
  final _renderer = RTCVideoRenderer();
  bool _ready = false;

  @override
  void initState() {
    super.initState();
    widget.stream.addListener(_bind);
    _renderer.initialize().then((_) {
      _ready = true;
      _bind();
      if (mounted) setState(() {});
    });
  }

  void _bind() {
    if (_ready) _renderer.srcObject = widget.stream.value;
  }

  @override
  void dispose() {
    widget.stream.removeListener(_bind);
    _renderer.srcObject = null;
    _renderer.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) => RTCVideoView(_renderer, objectFit: RTCVideoViewObjectFit.RTCVideoViewObjectFitCover);
}
