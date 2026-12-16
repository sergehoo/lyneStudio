import 'dart:io';

import 'package:crypto/crypto.dart';

/// Sur le réseau local, la régie a un certificat auto-signé : on ne l'accepte que si son empreinte SHA-256 est celle
/// donnée par le QR (« sha256:4f1c… »). Un certificat public valide est accepté normalement.
HttpClient pinnedHttpClient(String? fingerprint) {
  final expected = fingerprint?.toLowerCase().replaceFirst('sha256:', '').replaceAll(':', '');
  final client = HttpClient()..connectionTimeout = const Duration(seconds: 6);
  client.badCertificateCallback = (X509Certificate certificate, String host, int port) {
    if (expected == null || expected.isEmpty) return false;
    return sha256.convert(certificate.der).toString() == expected;
  };
  return client;
}
