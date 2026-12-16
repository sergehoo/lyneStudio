import 'package:flutter/material.dart';
import 'package:mobile_scanner/mobile_scanner.dart';

import '../data/config_store.dart';
import '../data/pairing_service.dart';
import '../domain/lyne_config.dart';
import 'broadcast_screen.dart';

/// Premier lancement : le scanner plein écran du QR de la régie (« Ajouter un téléphone »), ou la saisie du texte.
class ScanScreen extends StatefulWidget {
  const ScanScreen({super.key, required this.store, this.pairing});
  final ConfigStore store;
  final PairingService? pairing;

  @override
  State<ScanScreen> createState() => _ScanScreenState();
}

class _ScanScreenState extends State<ScanScreen> {
  late final PairingService _pairing = widget.pairing ?? PairingService();
  final _scanner = MobileScannerController(formats: const [BarcodeFormat.qrCode]);
  bool _busy = false;
  String? _error;

  @override
  void dispose() {
    _scanner.dispose();
    super.dispose();
  }

  Future<void> _onScanned(String raw) async {
    if (_busy) return;
    final LyneConfig config;
    try {
      config = _pairing.parse(raw);
    } on ConfigException catch (e) {
      setState(() => _error = e.message);
      return;
    }
    setState(() {
      _busy = true;
      _error = null;
    });
    await _scanner.stop();
    if (!mounted) return;
    final confirmed = await showModalBottomSheet<bool>(context: context, builder: (_) => _Confirm(config: config));
    if (confirmed != true) {
      setState(() => _busy = false);
      await _scanner.start();
      return;
    }
    try {
      final paired = await _pairing.handshake(config);
      await widget.store.save(paired);
      if (!mounted) return;
      await Navigator.of(context).pushReplacement(
        MaterialPageRoute<void>(builder: (_) => BroadcastScreen(config: paired, store: widget.store)),
      );
    } on ConfigException catch (e) {
      setState(() {
        _busy = false;
        _error = e.message;
      });
      await _scanner.start();
    }
  }

  Future<void> _manualEntry() async {
    final controller = TextEditingController();
    final text = await showDialog<String>(
      context: context,
      builder: (context) => AlertDialog(
        title: const Text('Saisir la configuration'),
        content: TextField(
          controller: controller,
          maxLines: 6,
          decoration: const InputDecoration(hintText: 'Collez le texte du QR ou le lien lynebroadcast://pair?d=…'),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(context), child: const Text('Annuler')),
          FilledButton(onPressed: () => Navigator.pop(context, controller.text), child: const Text('Valider')),
        ],
      ),
    );
    if (text != null && text.trim().isNotEmpty) await _onScanned(text);
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      body: Stack(
        fit: StackFit.expand,
        children: [
          MobileScanner(
            controller: _scanner,
            onDetect: (capture) {
              final raw = capture.barcodes.isEmpty ? null : capture.barcodes.first.rawValue;
              if (raw != null) _onScanned(raw);
            },
          ),
          // Cadre de visée.
          Center(
            child: Container(
              width: 250,
              height: 250,
              decoration: BoxDecoration(border: Border.all(color: Colors.white, width: 3), borderRadius: BorderRadius.circular(16)),
            ),
          ),
          SafeArea(
            child: Padding(
              padding: const EdgeInsets.all(20),
              child: Column(
                children: [
                  const Text('Scannez le QR « Ajouter un téléphone » de la régie Lyne',
                      textAlign: TextAlign.center, style: TextStyle(fontSize: 18, fontWeight: FontWeight.w600)),
                  const Spacer(),
                  if (_error != null)
                    Container(
                      padding: const EdgeInsets.all(12),
                      margin: const EdgeInsets.only(bottom: 12),
                      decoration: BoxDecoration(color: Colors.red.shade900.withValues(alpha: 0.85), borderRadius: BorderRadius.circular(10)),
                      child: Text(_error!, textAlign: TextAlign.center),
                    ),
                  if (_busy) const LinearProgressIndicator(),
                  TextButton.icon(onPressed: _busy ? null : _manualEntry, icon: const Icon(Icons.keyboard), label: const Text('Saisir à la main')),
                ],
              ),
            ),
          ),
        ],
      ),
    );
  }
}

class _Confirm extends StatelessWidget {
  const _Confirm({required this.config});
  final LyneConfig config;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.all(24),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          Text(config.slot.label, style: Theme.of(context).textTheme.headlineSmall),
          const SizedBox(height: 8),
          Text('Régie : ${config.regieHost} · ${config.mode == BroadcastMode.local ? 'réseau local' : 'Internet'}'),
          Text('Vidéo : ${config.videoProfile.label}${config.audioEnabled ? ' · avec le son' : ''}'),
          const SizedBox(height: 20),
          FilledButton(onPressed: () => Navigator.pop(context, true), child: const Text('Se connecter à la régie')),
          TextButton(onPressed: () => Navigator.pop(context, false), child: const Text('Annuler')),
        ],
      ),
    );
  }
}
