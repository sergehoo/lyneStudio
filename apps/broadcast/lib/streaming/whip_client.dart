import 'dart:async';
import 'dart:convert';
import 'dart:io';

import '../data/pinned_http.dart';

class WhipException implements Exception {
  WhipException(this.message, {this.fatal = false});
  final String message;
  final bool fatal; // inutile de réessayer (accès refusé, chemin inconnu)
  @override
  String toString() => message;
}

/// Publication WHIP (WebRTC-HTTP Ingestion Protocol) : l'offre SDP est envoyée en POST, la passerelle répond par sa
/// réponse SDP et l'adresse de la ressource créée (DELETE pour arrêter).
class WhipClient {
  WhipClient(this.endpoint, this.authorization, {this.fingerprint});


  final Uri endpoint;
  final String authorization;
  final String? fingerprint;

  Future<({String answer, Uri? resource})> publish(String offer) async {
    final client = pinnedHttpClient(fingerprint);
    try {
      final request = await client.postUrl(endpoint).timeout(const Duration(seconds: 6));
      request.headers.set(HttpHeaders.contentTypeHeader, 'application/sdp');
      request.headers.set(HttpHeaders.authorizationHeader, authorization);
      request.add(utf8.encode(offer));
      final response = await request.close().timeout(const Duration(seconds: 8));
      final body = await response.transform(utf8.decoder).join();
      switch (response.statusCode) {
        case 200:
        case 201:
          final location = response.headers.value(HttpHeaders.locationHeader);
          return (answer: body, resource: location == null ? null : endpoint.resolve(location));
        case 401:
        case 403:
          throw WhipException('Accès refusé par la passerelle de la régie : réappairez le téléphone.', fatal: true);
        case 404:
          throw WhipException("La passerelle de la régie ne connaît pas cette caméra : réappairez le téléphone.", fatal: true);
        default:
          throw WhipException('La passerelle de la régie a répondu ${response.statusCode}.');
      }
    } on SocketException {
      throw WhipException('Passerelle de la régie injoignable (${endpoint.host}:${endpoint.port}).');
    } on TimeoutException {
      throw WhipException('La passerelle de la régie ne répond pas à temps.');
    } finally {
      client.close(force: true);
    }
  }

  /// Fin de la publication : sans réponse, la passerelle la ferme d'elle-même à la coupure de la liaison.
  Future<void> stop(Uri resource) async {
    final client = pinnedHttpClient(fingerprint);
    try {
      final request = await client.deleteUrl(resource).timeout(const Duration(seconds: 3));
      request.headers.set(HttpHeaders.authorizationHeader, authorization);
      await (await request.close().timeout(const Duration(seconds: 3))).drain<void>();
    } on Object {
      // au mieux
    } finally {
      client.close(force: true);
    }
  }
}
