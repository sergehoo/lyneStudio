import 'dart:io';

import 'package:battery_plus/battery_plus.dart';
import 'package:connectivity_plus/connectivity_plus.dart';
import 'package:device_info_plus/device_info_plus.dart';
import 'package:flutter_webrtc/flutter_webrtc.dart';
import 'package:network_info_plus/network_info_plus.dart';

import '../domain/lyne_config.dart';

/// Ce que le téléphone dit de lui à la régie lors de la poignée de main (§4 du protocole).
class DeviceProbe {
  DeviceProbe({Battery? battery, Connectivity? connectivity, DeviceInfoPlugin? deviceInfo, NetworkInfo? networkInfo})
      : _battery = battery ?? Battery(),
        _connectivity = connectivity ?? Connectivity(),
        _deviceInfo = deviceInfo ?? DeviceInfoPlugin(),
        _networkInfo = networkInfo ?? NetworkInfo();

  static const appVersion = '0.1.0';

  final Battery _battery;
  final Connectivity _connectivity;
  final DeviceInfoPlugin _deviceInfo;
  final NetworkInfo _networkInfo;

  Future<({int level, bool charging})> battery() async {
    final level = await _battery.batteryLevel;
    final state = await _battery.batteryState;
    return (level: level, charging: state == BatteryState.charging || state == BatteryState.full);
  }

  Future<Map<String, dynamic>> _device() async {
    if (Platform.isIOS) {
      final ios = await _deviceInfo.iosInfo;
      return {'name': ios.name, 'model': ios.utsname.machine, 'os': 'iOS ${ios.systemVersion}', 'app_version': appVersion};
    }
    final android = await _deviceInfo.androidInfo;
    return {'name': android.model, 'model': '${android.manufacturer} ${android.model}', 'os': 'Android ${android.version.release}', 'app_version': appVersion};
  }

  Future<Map<String, dynamic>> _network() async {
    final types = await _connectivity.checkConnectivity();
    final type = types.contains(ConnectivityResult.wifi)
        ? 'wifi'
        : types.contains(ConnectivityResult.ethernet)
            ? 'ethernet'
            : types.contains(ConnectivityResult.mobile)
                ? 'cellular'
                : 'none';
    String? ip;
    try {
      ip = await _networkInfo.getWifiIP();
    } on Object {
      ip = null;
    }
    return {'type': type, 'local_ip': ?ip};
  }

  /// Les caméras que le système propose (leurs noms dépendent du téléphone).
  Future<List<Map<String, dynamic>>> cameras() async {
    final devices = await navigator.mediaDevices.enumerateDevices();
    return devices.where((d) => d.kind == 'videoinput').map((d) {
      final label = d.label.toLowerCase();
      return {'id': d.deviceId, 'label': d.label, 'facing': label.contains('front') || label.contains('avant') ? 'front' : 'back'};
    }).toList();
  }

  Future<Map<String, dynamic>> pairBody(PairingInvite invite) async {
    final power = await battery();
    return {
      'type': 'pair',
      'v': LyneConfig.supportedVersion,
      'pairing_token': invite.token,
      'device': await _device(),
      'battery': {'level': power.level, 'charging': power.charging},
      'network': await _network(),
      // SRT natif sur Android seulement (StreamPack) ; WHIP partout.
      'capabilities': {
        'cameras': await cameras(),
        'max_resolution': '1080p',
        'codecs': ['H264'],
        'protocols': [if (Platform.isAndroid) 'srt', 'whip'],
      },
    };
  }
}
