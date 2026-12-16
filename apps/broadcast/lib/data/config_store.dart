import 'dart:convert';

import 'package:shared_preferences/shared_preferences.dart';

import '../domain/lyne_config.dart';

/// Le profil de caméra gardé sur le téléphone : au relancement, la diffusion reprend sans rescanner.
class ConfigStore {
  static const _key = 'lyne.profile.v1';

  Future<LyneConfig?> load() async {
    final prefs = await SharedPreferences.getInstance();
    final raw = prefs.getString(_key);
    if (raw == null) return null;
    try {
      final config = LyneConfig.fromJson(jsonDecode(raw) as Map<String, dynamic>);
      return config.paired ? config : null;
    } on Object {
      await prefs.remove(_key); // profil abîmé ou d'une ancienne version : on repart du scan
      return null;
    }
  }

  Future<void> save(LyneConfig config) async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.setString(_key, jsonEncode(config.toJson()));
  }

  Future<void> forget() async {
    final prefs = await SharedPreferences.getInstance();
    await prefs.remove(_key);
  }
}
