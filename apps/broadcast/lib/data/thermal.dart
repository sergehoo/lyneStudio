import 'package:flutter/services.dart';

/// État thermique du système (iOS : ProcessInfo.thermalState ; Android 10+ : PowerManager), par le module natif de
/// l'application. Pas de température en degrés : les systèmes ne la donnent pas aux applications.
class ThermalProbe {
  static const _channel = MethodChannel('app.lyne.broadcast/thermal');

  /// nominal, fair, serious, critical, ou « inconnu ».
  Future<String> state() async {
    try {
      return await _channel.invokeMethod<String>('state') ?? 'inconnu';
    } on PlatformException {
      return 'inconnu';
    } on MissingPluginException {
      return 'inconnu';
    }
  }
}
