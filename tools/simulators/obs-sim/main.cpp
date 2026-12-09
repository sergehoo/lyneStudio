// Simulateur OBS en ligne de commande : lyne-obs-sim --port 4455 [--password secret]
// Permet d'essayer l'adaptateur OBS de Lyne Studio sans installer OBS.
// Non certifié : ne remplace pas un essai contre une vraie version d'OBS.

#include "ObsSimulator.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("lyne-obs-sim"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Simulateur obs-websocket 5 pour Lyne Presenter (non certifié)."));
    parser.addHelpOption();
    const QCommandLineOption portOption({ QStringLiteral("p"), QStringLiteral("port") },
                                        QStringLiteral("Port d'écoute sur 127.0.0.1 (défaut : 4455)."),
                                        QStringLiteral("port"), QStringLiteral("4455"));
    const QCommandLineOption passwordOption(QStringLiteral("password"),
                                            QStringLiteral("Mot de passe WebSocket exigé des clients."),
                                            QStringLiteral("mot-de-passe"));
    const QCommandLineOption streamOption(QStringLiteral("stream-active"),
                                          QStringLiteral("Démarre avec un flux déjà actif."));
    parser.addOption(portOption);
    parser.addOption(passwordOption);
    parser.addOption(streamOption);
    parser.process(app);

    QTextStream out(stdout);
    QTextStream err(stderr);

    bool portOk = false;
    const int port = parser.value(portOption).toInt(&portOk);
    if (!portOk || port < 0 || port > 65535) {
        err << "Port invalide.\n";
        return 2;
    }

    lyne::sim::ObsSimulator simulator;
    if (!simulator.listen(quint16(port), parser.value(passwordOption))) {
        err << "Impossible d'écouter sur le port " << port << " : " << simulator.errorString() << '\n';
        return 1;
    }
    if (parser.isSet(streamOption))
        simulator.setStreamActive(true);

    QObject::connect(&simulator, &lyne::sim::ObsSimulator::clientIdentified, &app,
                     [&out] { out << "client identifié\n" << Qt::flush; });
    QObject::connect(&simulator, &lyne::sim::ObsSimulator::requestReceived, &app,
                     [&out](const QString &type) { out << "requête : " << type << '\n' << Qt::flush; });

    out << "lyne-obs-sim prêt sur ws://127.0.0.1:" << simulator.port()
        << (parser.isSet(passwordOption) ? " (mot de passe exigé)" : " (sans mot de passe)") << '\n'
        << Qt::flush;
    return app.exec();
}
