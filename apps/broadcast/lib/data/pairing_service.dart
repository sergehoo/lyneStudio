import 'dart:async';
import 'dart:convert';
import 'dart:io';

import '../domain/lyne_config.dart';
import 'device_probe.dart';
import 'pinned_http.dart';

/// Appairage (§4 du protocole) : lire le QR, se présenter à la régie sur son canal sécurisé (clé épinglée), recevoir
/// le profil et les accès.
class PairingService {
  PairingService({DeviceProbe? probe}) : _probe = probe ?? DeviceProbe();

  final DeviceProbe _probe;

  PairingInvite parse(String scanned) => PairingInvite.parse(scanned);

  Future<LyneConfig> pair(PairingInvite invite) async {
    WebSocket? socket;
    try {
      socket = await WebSocket.connect(invite.regieUrl.toString(), customClient: pinnedHttpClient(invite.fingerprint))
          .timeout(const Duration(seconds: 8));
      socket.add(jsonEncode(await _probe.pairBody(invite)));
      final reply = await socket.first.timeout(const Duration(seconds: 10));
      final Object? json = reply is String ? jsonDecode(reply) : null;
      if (json is! Map<String, dynamic>) throw ConfigException('La régie a répondu, mais sa réponse est illisible.');
      return switch (json['type']) {
        'paired' => LyneConfig.fromPaired(invite, json),
        'refused' => throw ConfigException(json['reason'] as String? ?? 'La régie a refusé la connexion.'),
        _ => throw ConfigException('La régie a répondu, mais sa réponse est illisible.'),
      };
    } on HandshakeException {
      throw ConfigException('La clé de la régie ne correspond pas à celle du QR : connexion refusée.');
    } on SocketException {
      throw ConfigException('La régie (${invite.regieUrl.host}) ne répond pas : le téléphone est-il sur le même réseau ?');
    } on WebSocketException {
      throw ConfigException('La régie (${invite.regieUrl.host}) a refusé la connexion.');
    } on TimeoutException {
      throw ConfigException('La régie (${invite.regieUrl.host}) ne répond pas à temps.');
    } on StateError {
      throw ConfigException('La régie a fermé la connexion sans répondre.');
    } finally {
      await socket?.close();
    }
  }
}
