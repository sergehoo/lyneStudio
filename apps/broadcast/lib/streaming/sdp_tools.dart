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
