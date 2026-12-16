import 'dart:convert';

/// Une configuration refusée, avec la raison en clair (affichée telle quelle).
class ConfigException implements Exception {
  ConfigException(this.message);
  final String message;
  @override
  String toString() => message;
}

enum BroadcastMode { local, web }

class CameraSlot {
  const CameraSlot({required this.id, required this.label});
  final String id;
  final String label;

  Map<String, dynamic> toJson() => {'id': id, 'label': label};
}

class IceServer {
  const IceServer({required this.urls, this.username, this.credential});
  final List<String> urls;
  final String? username;
  final String? credential;

  factory IceServer.fromJson(Map<String, dynamic> json) {
    final urls = (json['urls'] is String ? [json['urls']] : (json['urls'] as List? ?? const [])).cast<String>();
    if (urls.isEmpty) throw ConfigException('Serveur ICE sans adresse.');
    return IceServer(urls: urls, username: json['username'] as String?, credential: json['credential'] as String?);
  }

  /// Au format attendu par RTCPeerConnection.
  Map<String, dynamic> toWebRtc() => {'urls': urls, 'username': ?username, 'credential': ?credential};

  Map<String, dynamic> toJson() => toWebRtc();
}

class VideoProfile {
  const VideoProfile({required this.width, required this.height, required this.fps, required this.bitrateKbps, this.codec = 'H264'});
  final int width;
  final int height;
  final int fps;
  final int bitrateKbps;
  final String codec;

  static const _sizes = {'720p': (1280, 720), '1080p': (1920, 1080)};

  factory VideoProfile.fromJson(Map<String, dynamic> json) {
    final resolution = json['resolution'] as String? ?? '1080p';
    final size = _sizes[resolution];
    if (size == null) throw ConfigException('Définition « $resolution » non gérée : 720p ou 1080p.');
    final fps = (json['fps'] as num? ?? 30).toInt();
    if (fps < 24 || fps > 60) throw ConfigException('Cadence $fps i/s hors des bornes (24 à 60).');
    final bitrate = (json['bitrate_kbps'] as num? ?? 4500).toInt();
    if (bitrate < 500 || bitrate > 20000) throw ConfigException('Débit $bitrate kbit/s hors des bornes (500 à 20 000).');
    final codec = (json['codec'] as String? ?? 'H264').toUpperCase();
    if (codec != 'H264') throw ConfigException('Codec « $codec » non géré : H264 seulement (la régie relit le flux en SRT).');
    return VideoProfile(width: size.$1, height: size.$2, fps: fps, bitrateKbps: bitrate, codec: codec);
  }

  String get resolution => height >= 1080 ? '1080p' : '720p';
  String get label => '$resolution · $fps i/s · ${(bitrateKbps / 1000).toStringAsFixed(1)} Mbit/s';

  Map<String, dynamic> toJson() => {'resolution': resolution, 'fps': fps, 'bitrate_kbps': bitrateKbps, 'codec': codec};
}

/// Ce que porte le QR de la régie (§3 du protocole) : un lien court, `lynebroadcast://pair?h=hôte:port&t=jeton&f=empreinte`.
/// Le jeton ne sert qu'une fois ; l'empreinte est celle de la clé de la régie, que l'application épingle.
class PairingInvite {
  const PairingInvite({required this.regieUrl, required this.token, required this.fingerprint});
  final Uri regieUrl; // wss://hôte:port/broadcast
  final String token;
  final String fingerprint; // « sha256:<hex> »

  static const scheme = 'lynebroadcast';

  static PairingInvite parse(String scanned) {
    final link = Uri.tryParse(scanned.trim());
    if (link == null || link.scheme != scheme || link.host != 'pair') throw ConfigException("Ce QR code n'est pas celui d'une régie Lyne.");
    final host = link.queryParameters['h'] ?? '';
    final token = link.queryParameters['t'] ?? '';
    final printParam = link.queryParameters['f'] ?? '';
    final address = Uri.tryParse('wss://$host/broadcast');
    if (host.isEmpty || address == null || address.host.isEmpty || !address.hasPort) throw ConfigException('QR incomplet : adresse de la régie.');
    if (token.length < 16) throw ConfigException('QR incomplet : jeton d’appairage.');
    final List<int> digest;
    try {
      digest = base64Url.decode(base64Url.normalize(printParam));
    } on FormatException {
      throw ConfigException('QR incomplet : empreinte de la régie illisible.');
    }
    if (digest.length != 32) throw ConfigException('QR incomplet : empreinte de la régie.');
    final hex = digest.map((b) => b.toRadixString(16).padLeft(2, '0')).join();
    return PairingInvite(regieUrl: address, token: token, fingerprint: 'sha256:$hex');
  }
}

/// Ce que la régie accorde au téléphone : son identité, et l'accès à la passerelle vidéo.
class PairingGrant {
  const PairingGrant({required this.phoneId, required this.name, required this.ingestAuth, required this.controlToken});
  final String phoneId;
  final String name;
  final String ingestAuth; // valeur exacte de l'en-tête Authorization envoyé à la passerelle WHIP
  final String controlToken; // présenté à chaque reconnexion au canal de contrôle

  Map<String, dynamic> toJson() => {'phone_id': phoneId, 'name': name, 'ingest_auth': ingestAuth, 'control_token': controlToken};
}

/// Où envoyer l'image : la passerelle WHIP de la régie, ou la régie elle-même en SRT (mode local, Android).
sealed class Ingest {
  const Ingest();
  Map<String, dynamic> toJson();
}

class WhipIngest extends Ingest {
  const WhipIngest(this.url, this.iceServers);
  final Uri? url; // null : la passerelle vidéo de la régie n'est pas prête
  final List<IceServer> iceServers;
  @override
  Map<String, dynamic> toJson() =>
      {'protocol': 'whip', 'whip_url': url?.toString() ?? '', 'ice_servers': iceServers.map((s) => s.toJson()).toList()};
}

/// SRT chiffré (AES), à débit fixe, directement vers la régie : le chemin de Larix, qui garde la qualité en Wi-Fi.
class SrtIngest extends Ingest {
  const SrtIngest({required this.host, required this.port, required this.passphrase, required this.latencyMs});
  final String host;
  final int port;
  final String passphrase;
  final int latencyMs;
  @override
  Map<String, dynamic> toJson() => {'protocol': 'srt', 'srt_url': 'srt://$host:$port', 'passphrase': passphrase, 'latency_ms': latencyMs};
}

/// Le profil d'une caméra Lyne, gardé sur le téléphone après l'appairage.
class LyneConfig {
  const LyneConfig({
    required this.regieUrl,
    required this.regieFingerprint,
    required this.slot,
    required this.mode,
    required this.ingest,
    required this.videoProfile,
    required this.audioEnabled,
    required this.grant,
  });

  static const supportedVersion = 1;

  final Uri regieUrl;
  final String regieFingerprint;
  final CameraSlot slot;
  final BroadcastMode mode;
  final Ingest ingest;
  Uri? get whipUrl => switch (ingest) { WhipIngest(:final url) => url, _ => null };
  List<IceServer> get iceServers => switch (ingest) { WhipIngest(:final iceServers) => iceServers, _ => const [] };
  final VideoProfile videoProfile;
  final bool audioEnabled;
  final PairingGrant grant;

  String get regieHost => regieUrl.host;

  static String _text(Map<String, dynamic> json, String key) {
    final value = json[key];
    if (value is! String || value.isEmpty) throw ConfigException('Réponse de la régie incomplète : « $key » manque.');
    return value;
  }

  /// Passerelle et accès (réponse « paired » ou « welcome ») : l'adresse WHIP peut être vide tant que la passerelle
  /// de la régie n'est pas prête.
  static ({Ingest ingest, String auth}) _access(Map<String, dynamic> json, BroadcastMode mode) {
    final ingest = json['ingest'];
    if (ingest is! Map<String, dynamic>) throw ConfigException('Réponse de la régie incomplète : « ingest » manque.');
    if (ingest['protocol'] == 'srt') {
      if (mode != BroadcastMode.local) throw ConfigException('SRT direct : réseau local seulement.');
      final url = Uri.tryParse(ingest['srt_url'] as String? ?? '');
      if (url == null || url.scheme != 'srt' || url.host.isEmpty || !url.hasPort) throw ConfigException('Adresse SRT de la régie invalide.');
      final passphrase = ingest['passphrase'];
      // Jamais d'image en clair : un mot de passe SRT valable (10 à 79 caractères) est exigé.
      if (passphrase is! String || passphrase.length < 10 || passphrase.length > 79) {
        throw ConfigException('Liaison SRT sans chiffrement valable : refusée.');
      }
      final latency = ((ingest['latency_ms'] as num?) ?? 200).toInt().clamp(80, 2000);
      return (ingest: SrtIngest(host: url.host, port: url.port, passphrase: passphrase, latencyMs: latency), auth: json['ingest_auth'] as String? ?? '');
    }
    if (ingest['protocol'] != 'whip') throw ConfigException('Transmission non gérée : SRT ou WHIP attendu.');
    final raw = ingest['whip_url'] as String? ?? '';
    Uri? whip;
    if (raw.isNotEmpty) {
      whip = Uri.tryParse(raw);
      // Les accès du téléphone passent dans cette requête : jamais en clair, même sur le réseau local.
      if (whip == null || whip.scheme != 'https') {
        throw ConfigException('Adresse de la passerelle invalide : une liaison chiffrée (https) est exigée.');
      }
    }
    final ice = (ingest['ice_servers'] as List? ?? const []).map((e) => IceServer.fromJson(e as Map<String, dynamic>)).toList();
    if (mode == BroadcastMode.web && !ice.any((s) => s.urls.any((u) => u.startsWith('turn')))) {
      throw ConfigException('Mode Internet sans serveur TURN : la liaison échouerait derrière beaucoup de réseaux.');
    }
    return (ingest: WhipIngest(whip, ice), auth: _text(json, 'ingest_auth'));
  }

  /// La réponse « paired » de la régie à l'appairage (§4).
  factory LyneConfig.fromPaired(PairingInvite invite, Map<String, dynamic> json) {
    if (json['v'] != supportedVersion) throw ConfigException('Version de régie ${json['v']} non gérée : mettez à jour Lyne Broadcast.');
    final mode = switch (json['mode']) {
      'local' => BroadcastMode.local,
      'web' => BroadcastMode.web,
      _ => throw ConfigException('Mode « ${json['mode']} » inconnu : local ou web.'),
    };
    final slot = json['slot'];
    if (slot is! Map<String, dynamic> || slot['id'] is! String) throw ConfigException('Réponse de la régie incomplète : emplacement de caméra.');
    final access = _access(json, mode);
    return LyneConfig(
      regieUrl: invite.regieUrl,
      regieFingerprint: invite.fingerprint,
      slot: CameraSlot(id: slot['id'] as String, label: slot['label'] as String? ?? slot['id'] as String),
      mode: mode,
      ingest: access.ingest,
      videoProfile: VideoProfile.fromJson((json['video_profile'] as Map<String, dynamic>?) ?? const {}),
      audioEnabled: (json['audio'] as Map<String, dynamic>?)?['enabled'] as bool? ?? true,
      grant: PairingGrant(
        phoneId: _text(json, 'phone_id'),
        name: json['name'] as String? ?? '',
        ingestAuth: access.auth,
        controlToken: _text(json, 'control_token'),
      ),
    );
  }

  /// Les accès redonnés par la régie à chaque reconnexion (« welcome ») : la passerelle a pu démarrer depuis.
  LyneConfig withAccess(Map<String, dynamic> welcome) {
    final access = _access(welcome, mode);
    return LyneConfig(
      regieUrl: regieUrl,
      regieFingerprint: regieFingerprint,
      slot: slot,
      mode: mode,
      ingest: access.ingest,
      videoProfile: videoProfile,
      audioEnabled: audioEnabled,
      grant: PairingGrant(phoneId: grant.phoneId, name: welcome['name'] as String? ?? grant.name, ingestAuth: access.auth, controlToken: grant.controlToken),
    );
  }

  /// Le profil gardé sur le téléphone.
  factory LyneConfig.fromJson(Map<String, dynamic> json) {
    final regie = Uri.tryParse(_text(json, 'regie_url'));
    if (regie == null || regie.scheme != 'wss') throw ConfigException('Profil abîmé : adresse de la régie.');
    final paired = LyneConfig.fromPaired(
      PairingInvite(regieUrl: regie, token: '', fingerprint: _text(json, 'regie_fingerprint')),
      {...json, 'v': supportedVersion, ...(json['grant'] as Map<String, dynamic>? ?? const {})},
    );
    return paired;
  }

  Map<String, dynamic> toJson() => {
        'regie_url': regieUrl.toString(),
        'regie_fingerprint': regieFingerprint,
        'slot': slot.toJson(),
        'mode': mode.name,
        'ingest': ingest.toJson(),
        'video_profile': videoProfile.toJson(),
        'audio': {'enabled': audioEnabled},
        'grant': grant.toJson(),
      };
}
