/// État de la diffusion, tel qu'affiché sur le téléphone et envoyé à la régie.
enum StreamStatus { idle, connecting, live, reconnecting, error }

/// État d'antenne donné par la régie (jamais deviné par le téléphone).
enum TallyState { off, preview, program }

/// Mesures d'une seconde de diffusion.
class Telemetry {
  const Telemetry({
    this.bitrateKbps = 0,
    this.fps = 0,
    this.packetLossPercent = 0,
    this.audioDb,
    this.battery,
    this.charging = false,
    this.thermal = 'inconnu',
  });

  final double bitrateKbps;
  final double fps;
  final double packetLossPercent;
  final double? audioDb; // niveau du micro, dBFS (null : pas de son ou pas de mesure)
  final int? battery;
  final bool charging;
  final String thermal; // nominal, fair, serious, critical, inconnu

  Telemetry copyWith({int? battery, bool? charging, String? thermal}) => Telemetry(
        bitrateKbps: bitrateKbps,
        fps: fps,
        packetLossPercent: packetLossPercent,
        audioDb: audioDb,
        battery: battery ?? this.battery,
        charging: charging ?? this.charging,
        thermal: thermal ?? this.thermal,
      );

  Map<String, dynamic> toJson(StreamStatus status) => {
        'type': 'telemetry',
        'state': status.name,
        'bitrate_kbps': bitrateKbps.round(),
        'fps': double.parse(fps.toStringAsFixed(1)),
        'packet_loss': double.parse(packetLossPercent.toStringAsFixed(2)),
        if (audioDb != null) 'audio_db': double.parse(audioDb!.toStringAsFixed(1)),
        if (battery != null) 'battery': battery,
        'charging': charging,
        'thermal': thermal,
      };
}

/// Attentes avant de retenter une liaison : de plus en plus longues, plafonnées ; une liaison réussie les remet à zéro.
/// Les mêmes que le récepteur SRT de Lyne.
class ReconnectPolicy {
  ReconnectPolicy([this.delays = const [Duration(milliseconds: 500), Duration(seconds: 1), Duration(seconds: 2), Duration(seconds: 4), Duration(seconds: 5)]]);

  final List<Duration> delays;
  int _attempt = 0;

  int get attempt => _attempt;

  Duration next() {
    final delay = delays[_attempt < delays.length ? _attempt : delays.length - 1];
    _attempt++;
    return delay;
  }

  void reset() => _attempt = 0;
}
