import 'package:flutter/material.dart';

import 'data/config_store.dart';
import 'domain/lyne_config.dart';
import 'ui/broadcast_screen.dart';
import 'ui/scan_screen.dart';

void main() {
  WidgetsFlutterBinding.ensureInitialized();
  runApp(const LyneBroadcastApp());
}

class LyneBroadcastApp extends StatelessWidget {
  const LyneBroadcastApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Lyne Broadcast',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(colorSchemeSeed: const Color(0xFF3D8BFD), brightness: Brightness.dark, useMaterial3: true),
      home: const StartupGate(),
    );
  }
}

/// Au lancement : un profil déjà appairé ouvre la diffusion ; sinon le scanner du QR de la régie.
class StartupGate extends StatefulWidget {
  const StartupGate({super.key});

  @override
  State<StartupGate> createState() => _StartupGateState();
}

class _StartupGateState extends State<StartupGate> {
  final _store = ConfigStore();
  late final Future<LyneConfig?> _profile = _store.load();

  @override
  Widget build(BuildContext context) {
    return FutureBuilder<LyneConfig?>(
      future: _profile,
      builder: (context, snapshot) {
        if (snapshot.connectionState != ConnectionState.done) {
          return const Scaffold(body: Center(child: CircularProgressIndicator()));
        }
        final profile = snapshot.data;
        return profile == null ? ScanScreen(store: _store) : BroadcastScreen(config: profile, store: _store);
      },
    );
  }
}
