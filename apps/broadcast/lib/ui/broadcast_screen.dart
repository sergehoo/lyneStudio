import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';

import '../data/config_store.dart';
import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';
import '../streaming/stream_engine_service.dart';
import 'scan_screen.dart';
import 'widgets/hud.dart';

/// L'écran de diffusion : aperçu plein écran, bordure tally pilotée par la régie, état, mesures, VU-mètre, commandes.
/// Toucher l'image : mise au point et exposition à cet endroit ; pincer : zoom.
class BroadcastScreen extends StatefulWidget {
  const BroadcastScreen({super.key, required this.config, required this.store});
  final LyneConfig config;
  final ConfigStore store;

  @override
  State<BroadcastScreen> createState() => _BroadcastScreenState();
}

class _BroadcastScreenState extends State<BroadcastScreen> with WidgetsBindingObserver {
  late final StreamEngineService _service = StreamEngineService(widget.config);
  final _renderer = RTCVideoRenderer();
  bool _rendererReady = false;
  bool _locked = false;
  bool _torch = false;
  bool _torchAvailable = false;
  double _zoom = 1;
  double _zoomAtPinch = 1;
  List<MediaDeviceInfo> _lenses = const [];
  String? _openError;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    SystemChrome.setPreferredOrientations([DeviceOrientation.landscapeLeft, DeviceOrientation.landscapeRight]);
    SystemChrome.setEnabledSystemUIMode(SystemUiMode.immersiveSticky);
    _service.addListener(_refresh);
    _service.engine.preview.addListener(_bindPreview);
    unawaited(_open());
  }

  Future<void> _open() async {
    await _renderer.initialize();
    _rendererReady = true;
    try {
      await _service.open();
      _lenses = await _service.engine.camera.lenses();
      _torchAvailable = await _service.engine.camera.hasTorch();
    } on Object {
      _openError = _service.message ?? "Impossible d'ouvrir la caméra.";
    }
    _bindPreview();
    _refresh();
  }

  void _bindPreview() {
    if (_rendererReady) _renderer.srcObject = _service.engine.preview.value;
  }

  void _refresh() {
    if (mounted) setState(() {});
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    // En arrière-plan, le système coupe la caméra : on arrête proprement, l'opérateur relance en revenant.
    if (state == AppLifecycleState.paused && _service.status != StreamStatus.idle) unawaited(_service.stopLive());
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _service.engine.preview.removeListener(_bindPreview);
    _service.removeListener(_refresh);
    _renderer.srcObject = null;
    _renderer.dispose();
    unawaited(_service.dispose());
    SystemChrome.setPreferredOrientations(DeviceOrientation.values);
    SystemChrome.setEnabledSystemUIMode(SystemUiMode.edgeToEdge);
    super.dispose();
  }

  Future<void> _toggleLive() async {
    if (_service.status == StreamStatus.idle || _service.status == StreamStatus.error) {
      await _service.goLive();
    } else {
      await _service.stopLive();
    }
  }

  Future<void> _nextLens() async {
    if (_lenses.length < 2) return;
    final current = _lenses.indexWhere((l) => l.deviceId == _service.engine.camera.currentLens);
    final next = _lenses[(current + 1) % _lenses.length];
    await _service.engine.camera.selectLens(next.deviceId);
    _torchAvailable = await _service.engine.camera.hasTorch();
    _torch = false;
    _zoom = 1;
    _refresh();
  }

  Future<void> _forget() async {
    final ok = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('Changer de régie ?'),
        content: Text('Ce téléphone oubliera « ${widget.config.slot.label} » ; il faudra scanner un nouveau QR.'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(context, false), child: const Text('Annuler')),
          FilledButton(onPressed: () => Navigator.pop(context, true), child: const Text('Oublier')),
        ],
      ),
    );
    if (ok != true) return;
    await _service.stopLive();
    await widget.store.forget();
    if (!mounted) return;
    await Navigator.of(context).pushReplacement(MaterialPageRoute<void>(builder: (_) => ScanScreen(store: widget.store)));
  }

  @override
  Widget build(BuildContext context) {
    final status = _service.status;
    final live = status == StreamStatus.live || status == StreamStatus.connecting || status == StreamStatus.reconnecting;
    final camera = _service.engine.camera;
    return Scaffold(
      backgroundColor: Colors.black,
      body: TallyFrame(
        tally: _service.tally,
        child: Stack(
          fit: StackFit.expand,
          children: [
            LayoutBuilder(
              builder: (context, box) => GestureDetector(
                onTapUp: (d) => camera.focusAt(d.localPosition.dx / box.maxWidth, d.localPosition.dy / box.maxHeight),
                onScaleStart: (_) => _zoomAtPinch = _zoom,
                onScaleUpdate: (d) {
                  if (d.pointerCount < 2) return;
                  _zoom = (_zoomAtPinch * d.scale).clamp(1.0, 10.0);
                  camera.setZoom(_zoom);
                },
                child: RTCVideoView(_renderer, objectFit: RTCVideoViewObjectFit.RTCVideoViewObjectFitCover),
              ),
            ),
            SafeArea(
              child: Padding(
                padding: const EdgeInsets.all(12),
                child: Row(
                  crossAxisAlignment: CrossAxisAlignment.stretch,
                  children: [
                    VuMeter(db: _service.telemetry.audioDb, muted: camera.muted),
                    const SizedBox(width: 12),
                    Expanded(
                      child: Column(
                        crossAxisAlignment: CrossAxisAlignment.start,
                        children: [
                          Row(children: [
                            StatusBadge(status: status, tally: _service.tally),
                            const SizedBox(width: 8),
                            Flexible(
                              child: Text(widget.config.grant.name.isEmpty ? widget.config.slot.label : widget.config.grant.name,
                                  overflow: TextOverflow.ellipsis),
                            ),
                          ]),
                          const SizedBox(height: 8),
                          TelemetryBar(telemetry: _service.telemetry, regieConnected: _service.regieConnected, live: status == StreamStatus.live),
                          const Spacer(),
                          if (_service.unpairedReason != null)
                            MessagePanel(text: '${_service.unpairedReason!} (⚙ : changer de régie)', error: true)
                          else if (_openError != null || _service.message != null)
                            MessagePanel(text: _openError ?? _service.message!, error: status == StreamStatus.error || _openError != null),
                        ],
                      ),
                    ),
                    const SizedBox(width: 12),
                    Column(
                      mainAxisAlignment: MainAxisAlignment.spaceBetween,
                      children: [
                        RoundControl(icon: Icons.settings, tooltip: 'Changer de régie', onPressed: _forget),
                        RoundControl(icon: Icons.cameraswitch, tooltip: 'Objectif suivant', onPressed: _lenses.length > 1 ? _nextLens : null),
                        GoLiveButton(live: live, onPressed: _openError == null && _service.unpairedReason == null ? _toggleLive : null),
                        RoundControl(
                          icon: _locked ? Icons.lock : Icons.lock_open,
                          tooltip: _locked ? 'Mise au point et exposition verrouillées' : 'Verrouiller mise au point et exposition',
                          active: _locked,
                          onPressed: () async {
                            _locked = !_locked;
                            await camera.setLocked(_locked);
                            _refresh();
                          },
                        ),
                        RoundControl(
                          icon: _torch ? Icons.flashlight_on : Icons.flashlight_off,
                          tooltip: 'Torche',
                          active: _torch,
                          onPressed: _torchAvailable
                              ? () async {
                                  _torch = !_torch;
                                  await camera.setTorch(_torch);
                                  _refresh();
                                }
                              : null,
                        ),
                        RoundControl(
                          icon: camera.muted ? Icons.mic_off : Icons.mic,
                          tooltip: camera.muted ? 'Micro coupé' : 'Couper le micro',
                          active: camera.muted,
                          onPressed: widget.config.audioEnabled
                              ? () {
                                  camera.setMuted(!camera.muted);
                                  _refresh();
                                }
                              : null,
                        ),
                      ],
                    ),
                  ],
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }
}
