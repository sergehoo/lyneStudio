import 'package:flutter/material.dart';

import '../../domain/broadcast_state.dart';

const _onAir = Color(0xFFE8254F);
const _preview = Color(0xFF35C27A);
const _warning = Color(0xFFF2A31B);

/// Bordure tally : rouge quand la régie met cette caméra à l'antenne, verte quand elle est dans PREVIEW.
class TallyFrame extends StatelessWidget {
  const TallyFrame({super.key, required this.tally, required this.child});
  final TallyState tally;
  final Widget child;

  @override
  Widget build(BuildContext context) {
    final color = switch (tally) { TallyState.program => _onAir, TallyState.preview => _preview, TallyState.off => Colors.transparent };
    return AnimatedContainer(
      duration: const Duration(milliseconds: 150),
      decoration: BoxDecoration(border: Border.all(color: color, width: tally == TallyState.off ? 0 : 10)),
      child: child,
    );
  }
}

/// Badge d'état : EN DIRECT (rouge, la régie l'a mise à l'antenne), PRÊT (vert, liaison établie), RECONNEXION (orange).
class StatusBadge extends StatelessWidget {
  const StatusBadge({super.key, required this.status, required this.tally});
  final StreamStatus status;
  final TallyState tally;

  @override
  Widget build(BuildContext context) {
    final (label, color) = switch (status) {
      StreamStatus.live when tally == TallyState.program => ('EN DIRECT', _onAir),
      StreamStatus.live => ('CONNECTÉ · PRÊT', _preview),
      StreamStatus.connecting => ('CONNEXION…', _warning),
      StreamStatus.reconnecting => ('RECONNEXION…', _warning),
      StreamStatus.error => ('ERREUR', _onAir),
      StreamStatus.idle => ('HORS LIGNE', Colors.grey.shade700),
    };
    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 6),
      decoration: BoxDecoration(color: color, borderRadius: BorderRadius.circular(6)),
      child: Text(label, style: const TextStyle(fontWeight: FontWeight.w800, letterSpacing: 1, color: Colors.white)),
    );
  }
}

/// Mesures en direct : débit, images par seconde, pertes, batterie, état thermique, liaison avec la régie.
class TelemetryBar extends StatelessWidget {
  const TelemetryBar({super.key, required this.telemetry, required this.regieConnected, required this.live});
  final Telemetry telemetry;
  final bool regieConnected;
  final bool live;

  @override
  Widget build(BuildContext context) {
    final thermalWarning = telemetry.thermal == 'serious' || telemetry.thermal == 'critical';
    final thermalLabel = switch (telemetry.thermal) {
      'nominal' => 'normale',
      'fair' => 'tiède',
      'serious' => 'chaud',
      'critical' => 'surchauffe',
      _ => '—',
    };
    return Wrap(
      spacing: 8,
      runSpacing: 6,
      children: [
        if (live) _Chip('${(telemetry.bitrateKbps / 1000).toStringAsFixed(1)} Mbit/s'),
        if (live) _Chip('${telemetry.fps.toStringAsFixed(0)} i/s'),
        if (live) _Chip('pertes ${telemetry.packetLossPercent.toStringAsFixed(1)} %', warn: telemetry.packetLossPercent > 2),
        if (telemetry.battery != null)
          _Chip('${telemetry.charging ? '⚡' : ''}${telemetry.battery} %', warn: !telemetry.charging && telemetry.battery! < 20),
        _Chip('température $thermalLabel', warn: thermalWarning),
        _Chip(regieConnected ? 'régie reliée' : 'régie non reliée', warn: !regieConnected),
      ],
    );
  }
}

class _Chip extends StatelessWidget {
  const _Chip(this.text, {this.warn = false});
  final String text;
  final bool warn;

  @override
  Widget build(BuildContext context) => Container(
        padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
        decoration: BoxDecoration(color: (warn ? _warning : Colors.black).withValues(alpha: 0.6), borderRadius: BorderRadius.circular(6)),
        child: Text(text, style: const TextStyle(fontSize: 12, fontFeatures: [FontFeature.tabularFigures()])),
      );
}

/// VU-mètre du micro, de -60 à 0 dBFS (vert, orange au-dessus de -12, rouge au-dessus de -3).
class VuMeter extends StatelessWidget {
  const VuMeter({super.key, required this.db, required this.muted});
  final double? db;
  final bool muted;

  @override
  Widget build(BuildContext context) {
    final level = muted || db == null ? 0.0 : ((db! + 60) / 60).clamp(0.0, 1.0);
    final color = db != null && db! > -3 ? _onAir : (db != null && db! > -12 ? _warning : _preview);
    return Container(
      width: 14,
      decoration: BoxDecoration(color: Colors.black54, borderRadius: BorderRadius.circular(4)),
      alignment: Alignment.bottomCenter,
      child: FractionallySizedBox(
        heightFactor: level,
        child: Container(decoration: BoxDecoration(color: color, borderRadius: BorderRadius.circular(4))),
      ),
    );
  }
}

/// Message en clair : erreur (rouge) ou reconnexion (orange).
class MessagePanel extends StatelessWidget {
  const MessagePanel({super.key, required this.text, required this.error});
  final String text;
  final bool error;

  @override
  Widget build(BuildContext context) => Container(
        padding: const EdgeInsets.all(10),
        decoration: BoxDecoration(color: (error ? _onAir : _warning).withValues(alpha: 0.85), borderRadius: BorderRadius.circular(8)),
        child: Text(text),
      );
}

/// Bouton rond ; grisé (onPressed nul) quand l'action n'est pas possible, avec sa raison au survol.
class RoundControl extends StatelessWidget {
  const RoundControl({super.key, required this.icon, required this.tooltip, required this.onPressed, this.active = false});
  final IconData icon;
  final String tooltip;
  final VoidCallback? onPressed;
  final bool active;

  @override
  Widget build(BuildContext context) => Tooltip(
        message: onPressed == null ? '$tooltip (indisponible sur ce téléphone)' : tooltip,
        child: IconButton.filled(
          onPressed: onPressed,
          icon: Icon(icon),
          style: IconButton.styleFrom(backgroundColor: active ? _warning : Colors.black54, foregroundColor: Colors.white),
        ),
      );
}

/// Le gros bouton : lancer la diffusion vers la régie, ou l'arrêter.
class GoLiveButton extends StatelessWidget {
  const GoLiveButton({super.key, required this.live, required this.onPressed});
  final bool live;
  final VoidCallback? onPressed;

  @override
  Widget build(BuildContext context) => SizedBox(
        width: 72,
        height: 72,
        child: FilledButton(
          onPressed: onPressed,
          style: FilledButton.styleFrom(shape: const CircleBorder(), backgroundColor: live ? Colors.white : _onAir, padding: EdgeInsets.zero),
          child: Icon(live ? Icons.stop : Icons.videocam, color: live ? _onAir : Colors.white, size: 34),
        ),
      );
}
