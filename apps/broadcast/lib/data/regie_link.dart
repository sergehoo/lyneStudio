import 'dart:async';
import 'dart:convert';
import 'dart:io';

import '../domain/broadcast_state.dart';
import '../domain/lyne_config.dart';
import 'pinned_http.dart';

/// Canal de contrôle avec la régie (§5 du protocole) : tally reçu, ordres reçus, télémétrie envoyée chaque seconde.
/// Se reconnecte seul ; sans régie, le tally retombe à « off » (jamais un faux « à l'antenne »).
class RegieLink {
  RegieLink(this._config);

  final LyneConfig _config;
  final _tally = StreamController<TallyState>.broadcast();
  final _commands = StreamController<String>.broadcast();
  final _connected = StreamController<bool>.broadcast();
  final _access = StreamController<Map<String, dynamic>>.broadcast();
  final _unpaired = StreamController<String>.broadcast();
  final _policy = ReconnectPolicy();
  WebSocket? _socket;
  Timer? _retry;
  bool _running = false;

  Stream<TallyState> get tally => _tally.stream;
  Stream<String> get commands => _commands.stream; // « start », « stop »
  Stream<bool> get connected => _connected.stream;
  Stream<Map<String, dynamic>> get access => _access.stream; // passerelle et accès, à chaque reconnexion
  Stream<String> get unpaired => _unpaired.stream; // la régie a retiré ce téléphone : la raison

  void start() {
    if (_running) return;
    _running = true;
    _connect();
  }

  Future<void> _connect() async {
    final grant = _config.grant;
    if (!_running) return;
    try {
      final socket = await WebSocket.connect(_config.regieUrl.toString(), customClient: pinnedHttpClient(_config.regieFingerprint))
          .timeout(const Duration(seconds: 8));
      _socket = socket;
      _policy.reset();
      _connected.add(true);
      socket.add(jsonEncode({'type': 'hello', 'phone_id': grant.phoneId, 'control_token': grant.controlToken, 'app_version': '0.1.0'}));
      for (final pending in _pendingLogs) {
        socket.add(jsonEncode({'type': 'log', 'message': pending}));
      }
      _pendingLogs.clear();
      socket.listen(_onMessage, onDone: _onClosed, onError: (_) => _onClosed(), cancelOnError: true);
    } on Object {
      _onClosed();
    }
  }

  void _onMessage(dynamic data) {
    if (data is! String) return;
    final Object? message;
    try {
      message = jsonDecode(data);
    } on FormatException {
      return;
    }
    if (message is! Map<String, dynamic>) return;
    switch (message['type']) {
      case 'welcome':
        _access.add(message);
      case 'refused':
        // Retiré par la régie (ou plus reconnu) : inutile de réessayer.
        _running = false;
        _unpaired.add(message['reason'] as String? ?? 'La régie ne reconnaît plus ce téléphone.');
      case 'tally':
        _tally.add(switch (message['state']) { 'program' => TallyState.program, 'preview' => TallyState.preview, _ => TallyState.off });
      case 'command':
        final action = message['action'];
        if (action is String) _commands.add(action);
    }
  }

  void _onClosed() {
    _socket = null;
    _connected.add(false);
    _tally.add(TallyState.off);
    if (!_running) return;
    _retry?.cancel();
    _retry = Timer(_policy.next(), _connect);
  }

  /// Une étape ou une erreur du téléphone, pour le journal de la régie ; gardée (20 au plus) tant que la liaison manque.
  final _pendingLogs = <String>[];
  void sendLog(String message) {
    final text = message.length > 300 ? message.substring(0, 300) : message;
    final socket = _socket;
    if (socket == null) {
      if (_pendingLogs.length < 20) _pendingLogs.add(text);
      return;
    }
    socket.add(jsonEncode({'type': 'log', 'message': text}));
  }

  void sendTelemetry(Telemetry telemetry, StreamStatus status) {
    final socket = _socket;
    if (socket == null) return;
    socket.add(jsonEncode(telemetry.toJson(status)));
  }

  Future<void> stop() async {
    _running = false;
    _retry?.cancel();
    await _socket?.close();
    _socket = null;
  }

  Future<void> dispose() async {
    await stop();
    await _tally.close();
    await _commands.close();
    await _connected.close();
    await _access.close();
    await _unpaired.close();
  }
}
