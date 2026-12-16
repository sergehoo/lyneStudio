/// Retouches de SDP, pures (essayées sans téléphone).
class SdpTools {
  static List<String> _lines(String sdp) => sdp.split(RegExp(r'\r?\n')).where((l) => l.isNotEmpty).toList();
  static String _join(List<String> lines) => '${lines.join('\r\n')}\r\n';

  /// Met en tête de la ligne m=video les formats du codec voulu (et leurs retransmissions), sans retirer les autres :
  /// la passerelle choisit le premier qu'elle accepte. Indispensable ici : MediaMTX ne redonne pas VP8/VP9 en SRT.
  static String preferCodec(String sdp, String codec) {
    final lines = _lines(sdp);
    final m = lines.indexWhere((l) => l.startsWith('m=video '));
    if (m < 0) return sdp;
    var end = lines.indexWhere((l) => l.startsWith('m='), m + 1);
    if (end < 0) end = lines.length;
    final section = lines.sublist(m, end);
    final preferred = <String>[];
    for (final line in section) {
      final match = RegExp(r'^a=rtpmap:(\d+) ([^/]+)/').firstMatch(line);
      if (match != null && match.group(2)!.toUpperCase() == codec.toUpperCase()) preferred.add(match.group(1)!);
    }
    if (preferred.isEmpty) return sdp;
    // Les retransmissions (rtx) qui accompagnent les formats retenus.
    for (final line in section) {
      final match = RegExp(r'^a=fmtp:(\d+) apt=(\d+)').firstMatch(line);
      if (match != null && preferred.contains(match.group(2))) preferred.add(match.group(1)!);
    }
    final parts = lines[m].split(' ');
    final head = parts.sublist(0, 3);
    final payloads = parts.sublist(3);
    final ordered = [...payloads.where(preferred.contains), ...payloads.where((p) => !preferred.contains(p))];
    lines[m] = [...head, ...ordered].join(' ');
    return _join(lines);
  }

  /// Plafonne le débit vidéo envoyé : posé dans la réponse de la passerelle, il borne ce que le téléphone envoie.
  /// Débits indiqués au codeur du téléphone, dans les lignes `a=fmtp` du codec vidéo de la réponse : départ près de la
  /// cible (sinon WebRTC part de ~300 kbit/s, en 320×180, et la passerelle ne le pousse pas à monter), plancher, plafond.
  static String bitrateHints(String sdp, String codec, int kbps) {
    final lines = _lines(sdp);
    final m = lines.indexWhere((l) => l.startsWith('m=video '));
    if (m < 0) return sdp;
    var end = lines.indexWhere((l) => l.startsWith('m='), m + 1);
    if (end < 0) end = lines.length;
    final payloads = <String>{};
    for (final line in lines.sublist(m, end)) {
      final match = RegExp(r'^a=rtpmap:(\d+) ([^/]+)/').firstMatch(line);
      if (match != null && match.group(2)!.toUpperCase() == codec.toUpperCase()) payloads.add(match.group(1)!);
    }
    final start = (kbps * 0.8).round();
    final floor = (kbps * 0.4).round();
    final hints = 'x-google-start-bitrate=$start;x-google-min-bitrate=$floor;x-google-max-bitrate=$kbps';
    for (var i = m; i < end; i++) {
      final match = RegExp(r'^a=fmtp:(\d+) (.*)$').firstMatch(lines[i]);
      if (match == null || !payloads.contains(match.group(1))) continue;
      final kept = match.group(2)!.split(';').where((p) => p.isNotEmpty && !p.trim().startsWith('x-google-')).join(';');
      lines[i] = 'a=fmtp:${match.group(1)} $kept;$hints';
    }
    return _join(lines);
  }

  static String capBitrate(String sdp, int kbps) {
    final lines = _lines(sdp);
    final m = lines.indexWhere((l) => l.startsWith('m=video '));
    if (m < 0) return sdp;
    var end = lines.indexWhere((l) => l.startsWith('m='), m + 1);
    if (end < 0) end = lines.length;
    final section = lines.sublist(m, end).where((l) => !l.startsWith('b=')).toList();
    final c = section.indexWhere((l) => l.startsWith('c='));
    section.insertAll(c >= 0 ? c + 1 : 1, ['b=AS:$kbps', 'b=TIAS:${kbps * 1000}']);
    return _join([...lines.sublist(0, m), ...section, ...lines.sublist(end)]);
  }
}
