import 'dart:async';
import 'dart:convert';
import 'dart:io';

import '../domain/lyne_config.dart';
import 'device_probe.dart';
import 'pinned_http.dart';

/// Appairage : lire le QR, puis se présenter à la régie (poignée de main) et recevoir les accès (§4 du protocole).
class PairingService {
  PairingService({DeviceProbe? probe}) : _probe = probe ?? DeviceProbe();

  final DeviceProbe _probe;

  LyneConfig parse(String scanned) => LyneConfig.parse(scanned);

  Future<LyneConfig> handshake(LyneConfig config) async {
    final body = jsonEncode(await _probe.handshakeBody(config));
    final client = pinnedHttpClient(config.regieFingerprint);
    try {
      final request = await client.postUrl(config.callbackUrl).timeout(const Duration(seconds: 8));
      request.headers.contentType = ContentType.json;
      request.add(utf8.encode(body));
      final response = await request.close().timeout(const Duration(seconds: 10));
      final text = await response.transform(utf8.decoder).join();
      switch (response.statusCode) {
        case 200:
          final Object? json;
          try {
            json = jsonDecode(text);
          } on FormatException {
            throw ConfigException('La régie a répondu, mais sa réponse est illisible.');
          }
          if (json is! Map<String, dynamic>) throw ConfigException('La régie a répondu, mais sa réponse est illisible.');
          return config.copyWith(grant: PairingGrant.fromJson(json));
        case 401:
          throw ConfigException('Ce QR a expiré ou a déjà servi : demandez-en un nouveau à la régie.');
        case 409:
          throw ConfigException('La ${config.slot.label} est déjà prise par un autre téléphone.');
        case 426:
          throw ConfigException('La régie demande une autre version de Lyne Broadcast : mettez à jour.');
        default:
          throw ConfigException('La régie a refusé la connexion (code ${response.statusCode}).');
      }
    } on HandshakeException {
      throw ConfigException("Le certificat de la régie ne correspond pas à celui du QR : connexion refusée.");
    } on SocketException {
      throw ConfigException('La régie (${config.callbackUrl.host}) ne répond pas : le téléphone est-il sur le même réseau ?');
    } on TimeoutException {
      throw ConfigException('La régie (${config.callbackUrl.host}) ne répond pas à temps.');
    } finally {
      client.close(force: true);
    }
  }
}
