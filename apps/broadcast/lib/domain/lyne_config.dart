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
  Map<String, dynamic> toWebRtc() => {
        'urls': urls,
        if (username != null) 'username': username,
        if (credential != null) 'credential': credential,
      };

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

/// Ce que la régie accorde au téléphone après la poignée de main.
class PairingGrant {
  const PairingGrant({required this.phoneId, required this.name, required this.ingestAuth, required this.controlUrl, required this.controlToken});
  final String phoneId;
  final String name;
  final String ingestAuth; // valeur exacte de l'en-tête Authorization envoyé à la passerelle WHIP
  final Uri controlUrl;
  final String controlToken;

  factory PairingGrant.fromJson(Map<String, dynamic> json) {
    String text(String key) {
      final value = json[key];
      if (value is! String || value.isEmpty) throw ConfigException('Réponse de la régie incomplète : « $key » manque.');
      return value;
    }

    final control = Uri.tryParse(text('control_url'));
    if (control == null || !(control.scheme == 'wss' || control.scheme == 'ws')) {
      throw ConfigException('Réponse de la régie : canal de contrôle invalide.');
    }
    return PairingGrant(
      phoneId: text('phone_id'),
      name: json['name'] as String? ?? '',
      ingestAuth: text('ingest_auth'),
      controlUrl: control,
      controlToken: text('control_token'),
    );
  }

  Map<String, dynamic> toJson() => {
        'phone_id': phoneId,
        'name': name,
        'ingest_auth': ingestAuth,
        'control_url': controlUrl.toString(),
        'control_token': controlToken,
      };
}

/// Le profil d'une caméra Lyne : ce que dit le QR de la régie (§3 du protocole), puis ce qu'elle accorde (grant).
class LyneConfig {
  const LyneConfig({
    required this.sessionId,
    required this.slot,
    required this.mode,
    required this.expiresAt,
    required this.pairingToken,
    required this.callbackUrl,
    required this.whipUrl,
    required this.iceServers,
    required this.videoProfile,
    required this.audioEnabled,
    this.regieFingerprint,
    this.grant,
  });

  static const supportedVersion = 1;
  static const deepLinkScheme = 'lynebroadcast';

  final String sessionId;
  final CameraSlot slot;
  final BroadcastMode mode;
  final DateTime expiresAt;
  final String pairingToken;
  final Uri callbackUrl;
  final String? regieFingerprint;
  final Uri whipUrl;
  final List<IceServer> iceServers;
  final VideoProfile videoProfile;
  final bool audioEnabled;
  final PairingGrant? grant;

  bool get paired => grant != null;
  String get regieHost => whipUrl.host;

  /// Ce que le scanner a lu : le JSON lui-même, ou un lien `lynebroadcast://pair?d=…` (le JSON en base64url).
  static LyneConfig parse(String scanned, {DateTime? now}) {
    final raw = scanned.trim();
    String json = raw;
    if (raw.startsWith('$deepLinkScheme://')) {
      final data = Uri.tryParse(raw)?.queryParameters['d'];
      if (data == null || data.isEmpty) throw ConfigException('Lien Lyne Broadcast incomplet.');
      try {
        json = utf8.decode(base64Url.decode(base64Url.normalize(data)));
      } on FormatException {
        throw ConfigException('Lien Lyne Broadcast illisible.');
      }
    }
    final Object? decoded;
    try {
      decoded = jsonDecode(json);
    } on FormatException {
      throw ConfigException("Ce QR code n'est pas celui d'une régie Lyne.");
    }
    if (decoded is! Map<String, dynamic>) throw ConfigException("Ce QR code n'est pas celui d'une régie Lyne.");
    return LyneConfig.fromJson(decoded, now: now ?? DateTime.now().toUtc(), checkExpiry: true);
  }

  factory LyneConfig.fromJson(Map<String, dynamic> json, {DateTime? now, bool checkExpiry = false}) {
    if (json['type'] != 'lyne-broadcast') throw ConfigException("Ce QR code n'est pas celui d'une régie Lyne.");
    final version = json['v'];
    if (version != supportedVersion) {
      throw ConfigException('Version de régie $version non gérée : mettez à jour Lyne Broadcast.');
    }
    String text(String key) {
      final value = json[key];
      if (value is! String || value.isEmpty) throw ConfigException('QR incomplet : « $key » manque.');
      return value;
    }

    final mode = switch (json['mode']) {
      'local' => BroadcastMode.local,
      'web' => BroadcastMode.web,
      _ => throw ConfigException('Mode « ${json['mode']} » inconnu : local ou web.'),
    };
    final expires = DateTime.tryParse(text('expires_at'));
    if (expires == null) throw ConfigException("QR invalide : date d'expiration illisible.");
    if (checkExpiry && !expires.toUtc().isAfter(now ?? DateTime.now().toUtc())) {
      throw ConfigException('Ce QR a expiré : demandez-en un nouveau à la régie.');
    }
    final callback = Uri.tryParse(text('callback_url'));
    if (callback == null || !(callback.scheme == 'https' || (callback.scheme == 'http' && mode == BroadcastMode.local))) {
      throw ConfigException('Adresse de la régie invalide (https exigé hors du réseau local).');
    }
    final slotJson = json['camera_slot'];
    if (slotJson is! Map<String, dynamic> || slotJson['id'] is! String) throw ConfigException('QR incomplet : emplacement de caméra.');
    final ingest = json['ingest'];
    if (ingest is! Map<String, dynamic> || ingest['protocol'] != 'whip') throw ConfigException('Transmission non gérée : WHIP attendu.');
    final whip = Uri.tryParse(ingest['whip_url'] as String? ?? '');
    if (whip == null || !(whip.scheme == 'https' || (whip.scheme == 'http' && mode == BroadcastMode.local))) {
      throw ConfigException('Adresse de la passerelle invalide (https exigé hors du réseau local).');
    }
    final ice = (ingest['ice_servers'] as List? ?? const []).map((e) => IceServer.fromJson(e as Map<String, dynamic>)).toList();
    if (mode == BroadcastMode.web && !ice.any((s) => s.urls.any((u) => u.startsWith('turn')))) {
      throw ConfigException('Mode Internet sans serveur TURN : la liaison échouerait derrière beaucoup de réseaux.');
    }
    final grantJson = json['grant'];
    return LyneConfig(
      sessionId: text('session_id'),
      slot: CameraSlot(id: slotJson['id'] as String, label: slotJson['label'] as String? ?? slotJson['id'] as String),
      mode: mode,
      expiresAt: expires,
      pairingToken: text('pairing_token'),
      callbackUrl: callback,
      regieFingerprint: json['regie_fingerprint'] as String?,
      whipUrl: whip,
      iceServers: ice,
      videoProfile: VideoProfile.fromJson((json['video_profile'] as Map<String, dynamic>?) ?? const {}),
      audioEnabled: (json['audio'] as Map<String, dynamic>?)?['enabled'] as bool? ?? true,
      grant: grantJson is Map<String, dynamic> ? PairingGrant.fromJson(grantJson) : null,
    );
  }

  LyneConfig copyWith({PairingGrant? grant, VideoProfile? videoProfile}) => LyneConfig(
        sessionId: sessionId,
        slot: slot,
        mode: mode,
        expiresAt: expiresAt,
        pairingToken: pairingToken,
        callbackUrl: callbackUrl,
        regieFingerprint: regieFingerprint,
        whipUrl: whipUrl,
        iceServers: iceServers,
        videoProfile: videoProfile ?? this.videoProfile,
        audioEnabled: audioEnabled,
        grant: grant ?? this.grant,
      );

  Map<String, dynamic> toJson() => {
        'v': supportedVersion,
        'type': 'lyne-broadcast',
        'session_id': sessionId,
        'camera_slot': slot.toJson(),
        'mode': mode.name,
        'expires_at': expiresAt.toUtc().toIso8601String(),
        'pairing_token': pairingToken,
        'callback_url': callbackUrl.toString(),
        if (regieFingerprint != null) 'regie_fingerprint': regieFingerprint,
        'ingest': {'protocol': 'whip', 'whip_url': whipUrl.toString(), 'ice_servers': iceServers.map((s) => s.toJson()).toList()},
        'video_profile': videoProfile.toJson(),
        'audio': {'enabled': audioEnabled},
        if (grant != null) 'grant': grant!.toJson(),
      };
}
