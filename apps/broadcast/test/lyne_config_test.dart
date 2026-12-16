import 'dart:convert';

import 'package:flutter_test/flutter_test.dart';
import 'package:lyne_broadcast/domain/broadcast_state.dart';
import 'package:lyne_broadcast/domain/lyne_config.dart';
import 'package:lyne_broadcast/streaming/sdp_tools.dart';

Map<String, dynamic> qr({String mode = 'local', String expires = '2026-12-16T12:10:00Z', Object v = 1, List<Map<String, dynamic>>? ice}) => {
      'v': v,
      'type': 'lyne-broadcast',
      'session_id': 's_7f3a9c',
      'camera_slot': {'id': 'cam3', 'label': 'Caméra 3'},
      'mode': mode,
      'expires_at': expires,
      'pairing_token': 'pt_9d2c',
      'callback_url': mode == 'local' ? 'http://10.20.1.46:8443/broadcast/handshake' : 'https://regie.example.org/broadcast/handshake',
      'regie_fingerprint': 'sha256:4f1c',
      'ingest': {
        'protocol': 'whip',
        'whip_url': mode == 'local' ? 'http://10.20.1.46:8889/cam3/whip' : 'https://regie.example.org/cam3/whip',
        'ice_servers': ice ?? [{'urls': ['stun:stun.example.org:3478']}],
      },
      'video_profile': {'resolution': '1080p', 'fps': 30, 'bitrate_kbps': 4500, 'codec': 'H264'},
      'audio': {'enabled': true},
    };

final now = DateTime.utc(2026, 12, 16, 12, 0);

void main() {
  group('QR de la régie', () {
    test('un QR valide donne le profil complet', () {
      final config = LyneConfig.parse(jsonEncode(qr()), now: now);
      expect(config.slot.label, 'Caméra 3');
      expect(config.mode, BroadcastMode.local);
      expect(config.whipUrl.toString(), 'http://10.20.1.46:8889/cam3/whip');
      expect(config.videoProfile.width, 1920);
      expect(config.videoProfile.label, '1080p · 30 i/s · 4.5 Mbit/s');
      expect(config.paired, isFalse);
    });

    test('le lien lynebroadcast:// porte le même contenu', () {
      final link = 'lynebroadcast://pair?d=${base64Url.encode(utf8.encode(jsonEncode(qr()))).replaceAll('=', '')}';
      expect(LyneConfig.parse(link, now: now).sessionId, 's_7f3a9c');
    });

    test('refus en clair : expiré, étranger, autre version, profil hors bornes', () {
      expect(() => LyneConfig.parse(jsonEncode(qr(expires: '2026-12-16T11:59:00Z')), now: now),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('expiré'))));
      expect(() => LyneConfig.parse('https://example.org', now: now), throwsA(isA<ConfigException>()));
      expect(() => LyneConfig.parse(jsonEncode({...qr(), 'type': 'autre'}), now: now), throwsA(isA<ConfigException>()));
      expect(() => LyneConfig.parse(jsonEncode(qr(v: 2)), now: now),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('mettez à jour'))));
      final tooFast = qr()..['video_profile'] = {'resolution': '1080p', 'fps': 120, 'bitrate_kbps': 4500};
      expect(() => LyneConfig.parse(jsonEncode(tooFast), now: now), throwsA(isA<ConfigException>()));
      final vp8 = qr()..['video_profile'] = {'resolution': '720p', 'fps': 30, 'bitrate_kbps': 3000, 'codec': 'VP8'};
      expect(() => LyneConfig.parse(jsonEncode(vp8), now: now), throwsA(isA<ConfigException>()));
    });

    test("Internet : https et serveur TURN exigés", () {
      expect(() => LyneConfig.parse(jsonEncode(qr(mode: 'web')), now: now),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('TURN'))));
      final ok = qr(mode: 'web', ice: [
        {'urls': ['turn:turn.example.org:3478'], 'username': 'u', 'credential': 'c'}
      ]);
      expect(LyneConfig.parse(jsonEncode(ok), now: now).mode, BroadcastMode.web);
      final insecure = qr(mode: 'web', ice: [
        {'urls': 'turn:turn.example.org:3478'}
      ])..['callback_url'] = 'http://regie.example.org/h';
      expect(() => LyneConfig.parse(jsonEncode(insecure), now: now), throwsA(isA<ConfigException>()));
    });

    test('le profil appairé se relit tel quel, même après expiration du QR', () {
      final grant = PairingGrant.fromJson({
        'phone_id': 'ph_51c2',
        'name': 'Caméra 3',
        'ingest_auth': 'Bearer cam3:secret',
        'control_url': 'wss://10.20.1.46:8443/broadcast/control',
        'control_token': 'ct_a81f',
      });
      final paired = LyneConfig.parse(jsonEncode(qr()), now: now).copyWith(grant: grant);
      final stored = LyneConfig.fromJson(jsonDecode(jsonEncode(paired.toJson())) as Map<String, dynamic>);
      expect(stored.paired, isTrue);
      expect(stored.grant!.controlUrl.scheme, 'wss');
      expect(stored.toJson(), paired.toJson());
      expect(() => PairingGrant.fromJson({'phone_id': 'x'}), throwsA(isA<ConfigException>()));
    });
  });

  group('SDP', () {
    const offer = 'v=0\r\n'
        'm=audio 9 UDP/TLS/RTP/SAVPF 111\r\n'
        'a=rtpmap:111 opus/48000/2\r\n'
        'm=video 9 UDP/TLS/RTP/SAVPF 96 97 102 103 104\r\n'
        'c=IN IP4 0.0.0.0\r\n'
        'a=rtpmap:96 VP8/90000\r\n'
        'a=rtpmap:97 rtx/90000\r\n'
        'a=fmtp:97 apt=96\r\n'
        'a=rtpmap:102 H264/90000\r\n'
        'a=rtpmap:103 rtx/90000\r\n'
        'a=fmtp:103 apt=102\r\n'
        'a=rtpmap:104 VP9/90000\r\n';

    test('H.264 passe en tête, avec sa retransmission, sans rien retirer', () {
      final sdp = SdpTools.preferCodec(offer, 'H264');
      expect(sdp, contains('m=video 9 UDP/TLS/RTP/SAVPF 102 103 96 97 104\r\n'));
      expect(sdp, contains('m=audio 9 UDP/TLS/RTP/SAVPF 111\r\n'));
      expect(SdpTools.preferCodec('v=0\r\nm=audio 9 X 0\r\n', 'H264'), 'v=0\r\nm=audio 9 X 0\r\n');
    });

    test('le débit vidéo est plafonné dans la section vidéo seulement', () {
      final sdp = SdpTools.capBitrate('$offer' 'b=AS:9999\r\n', 4500);
      final video = sdp.substring(sdp.indexOf('m=video'));
      expect(video, contains('c=IN IP4 0.0.0.0\r\nb=AS:4500\r\nb=TIAS:4500000\r\n'));
      expect(video, isNot(contains('9999')));
      expect(sdp.substring(0, sdp.indexOf('m=video')), isNot(contains('b=AS')));
    });
  });

  test('reconnexion : attentes croissantes, plafonnées, remises à zéro', () {
    final policy = ReconnectPolicy();
    final waits = List.generate(7, (_) => policy.next().inMilliseconds);
    expect(waits, [500, 1000, 2000, 4000, 5000, 5000, 5000]);
    policy.reset();
    expect(policy.next().inMilliseconds, 500);
  });
}
