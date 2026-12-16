import 'dart:convert';

import 'package:flutter_test/flutter_test.dart';
import 'package:lyne_broadcast/domain/broadcast_state.dart';
import 'package:lyne_broadcast/domain/lyne_config.dart';
import 'package:lyne_broadcast/streaming/sdp_tools.dart';

final fingerprint = List<int>.generate(32, (i) => i * 7 % 256);
final link = 'lynebroadcast://pair?h=10.20.1.46:9443&t=Qk3fV0x9aZ2mT8pLr4sYcw'
    '&f=${base64Url.encode(fingerprint).replaceAll('=', '')}';

Map<String, dynamic> paired({String whip = 'https://10.20.1.46:8889/ph_51c2a8f0/whip', String mode = 'local', List<Map<String, dynamic>>? ice}) => {
      'type': 'paired',
      'v': 1,
      'phone_id': 'ph_51c2a8f0',
      'name': 'Caméra 3',
      'slot': {'id': 'ph_51c2a8f0', 'label': 'Caméra 3'},
      'mode': mode,
      'control_token': 'ct_a81f0000000000000000000000000000000000000',
      'ingest': {'protocol': 'whip', 'whip_url': whip, 'ice_servers': ice ?? []},
      'ingest_auth': 'Bearer ph_51c2a8f0:secret',
      'video_profile': {'resolution': '1080p', 'fps': 30, 'bitrate_kbps': 4500, 'codec': 'H264'},
      'audio': {'enabled': true},
    };

void main() {
  group('QR de la régie', () {
    test('le lien court donne l’adresse, le jeton et l’empreinte à épingler', () {
      final invite = PairingInvite.parse(link);
      expect(invite.regieUrl.toString(), 'wss://10.20.1.46:9443/broadcast');
      expect(invite.token, 'Qk3fV0x9aZ2mT8pLr4sYcw');
      expect(invite.fingerprint, 'sha256:${fingerprint.map((b) => b.toRadixString(16).padLeft(2, '0')).join()}');
    });

    test('refus en clair : QR étranger, adresse, jeton ou empreinte manquants', () {
      expect(() => PairingInvite.parse('https://example.org'), throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('régie Lyne'))));
      expect(() => PairingInvite.parse('lynebroadcast://pair?t=Qk3fV0x9aZ2mT8pLr4sYcw&f=AA'), throwsA(isA<ConfigException>()));
      expect(() => PairingInvite.parse(link.replaceFirst('t=Qk3fV0x9aZ2mT8pLr4sYcw', 't=court')), throwsA(isA<ConfigException>()));
      expect(() => PairingInvite.parse(link.replaceFirst(RegExp(r'f=.*'), 'f=AAAA')),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('empreinte'))));
    });
  });

  group('Réponse de la régie', () {
    test('le profil complet, gardé puis relu à l’identique', () {
      final config = LyneConfig.fromPaired(PairingInvite.parse(link), paired());
      expect(config.slot.label, 'Caméra 3');
      expect(config.whipUrl.toString(), 'https://10.20.1.46:8889/ph_51c2a8f0/whip');
      expect(config.videoProfile.label, '1080p · 30 i/s · 4.5 Mbit/s');
      expect(config.grant.ingestAuth, 'Bearer ph_51c2a8f0:secret');
      final stored = LyneConfig.fromJson(jsonDecode(jsonEncode(config.toJson())) as Map<String, dynamic>);
      expect(stored.toJson(), config.toJson());
      expect(stored.regieFingerprint, config.regieFingerprint);
    });

    test('passerelle pas encore prête : appairé quand même, adresse redonnée à la reconnexion', () {
      final config = LyneConfig.fromPaired(PairingInvite.parse(link), paired(whip: ''));
      expect(config.whipUrl, isNull);
      final later = config.withAccess({'type': 'welcome', 'name': 'Caméra 3', ...paired()});
      expect(later.whipUrl, isNotNull);
      expect(later.grant.controlToken, config.grant.controlToken);
    });

    test('refus en clair : autre version, profil hors bornes, Internet sans TURN ni https', () {
      final invite = PairingInvite.parse(link);
      expect(() => LyneConfig.fromPaired(invite, {...paired(), 'v': 2}),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('mettez à jour'))));
      expect(() => LyneConfig.fromPaired(invite, {...paired(), 'video_profile': {'resolution': '4K'}}), throwsA(isA<ConfigException>()));
      expect(() => LyneConfig.fromPaired(invite, {...paired(), 'video_profile': {'codec': 'VP8'}}), throwsA(isA<ConfigException>()));
      expect(() => LyneConfig.fromPaired(invite, paired(mode: 'web', whip: 'https://regie.example.org/c/whip')),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('TURN'))));
      expect(() => LyneConfig.fromPaired(invite, paired(mode: 'web', whip: 'http://regie.example.org/c/whip', ice: [{'urls': 'turn:t.example.org'}])),
          throwsA(isA<ConfigException>()));
      // Les accès du téléphone ne passent jamais en clair, même sur le réseau local.
      expect(() => LyneConfig.fromPaired(invite, paired(whip: 'http://10.20.1.46:8889/ph_51c2a8f0/whip')),
          throwsA(isA<ConfigException>().having((e) => e.message, 'message', contains('https'))));
      expect(LyneConfig.fromPaired(invite, paired(mode: 'web', whip: 'https://regie.example.org/c/whip', ice: [{'urls': 'turn:t.example.org'}])).mode,
          BroadcastMode.web);
      final incomplete = paired()..remove('control_token');
      expect(() => LyneConfig.fromPaired(invite, incomplete), throwsA(isA<ConfigException>()));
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
    });

    test('le débit vidéo est plafonné dans la section vidéo seulement', () {
      final sdp = SdpTools.capBitrate('${offer}b=AS:9999\r\n', 4500);
      final video = sdp.substring(sdp.indexOf('m=video'));
      expect(video, contains('c=IN IP4 0.0.0.0\r\nb=AS:4500\r\nb=TIAS:4500000\r\n'));
      expect(video, isNot(contains('9999')));
      expect(sdp.substring(0, sdp.indexOf('m=video')), isNot(contains('b=AS')));
    });
  });

  test('reconnexion : attentes croissantes, plafonnées, remises à zéro', () {
    final policy = ReconnectPolicy();
    expect(List.generate(7, (_) => policy.next().inMilliseconds), [500, 1000, 2000, 4000, 5000, 5000, 5000]);
    policy.reset();
    expect(policy.next().inMilliseconds, 500);
  });
}
