#include "control/LocalControlServer.h"
#include "core/AppInfo.h"
#include "core/Journal.h"
#include "hardware/SerialPortScanner.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"
#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaLab.h"
#include "media/MediaProbe.h"
#include "outputs/OutputController.h"
#include "outputs/ScreenManager.h"
#include "presentation/LiveState.h"
#include "selftest/SelfTest.h"

#include <QCommandLineParser>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>
#include <QTimer>

#ifndef LYNE_VERSION
#define LYNE_VERSION "0.0.0"
#endif

using namespace lyne;

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setOrganizationName(QStringLiteral("Lyne Presenter"));
    QGuiApplication::setApplicationName(QStringLiteral("Lyne Studio"));
    QGuiApplication::setApplicationVersion(QStringLiteral(LYNE_VERSION));
    QQuickStyle::setStyle(QStringLiteral("Basic"));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Lyne Studio — régie audiovisuelle (preuve technique, Phase 0)."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption capabilitiesOption(QStringLiteral("capabilities"),
        QStringLiteral("Affiche en JSON ce que le backend multimédia de ce poste déclare décoder, puis quitte."));
    const QCommandLineOption probeOption(QStringLiteral("probe"),
        QStringLiteral("Teste le décodage d'un fichier, affiche le résultat en JSON, puis quitte."), QStringLiteral("fichier"));
    const QCommandLineOption selftestOption(QStringLiteral("selftest"),
        QStringLiteral("Lance l'autotest de bout en bout et écrit captures et rapport.json dans <dossier>."), QStringLiteral("dossier"));
    const QCommandLineOption screenOption(QStringLiteral("selftest-screen"),
        QStringLiteral("Autotest : nom (ou partie du nom) de l'écran cible. Défaut : écran principal."), QStringLiteral("nom"));
    const QCommandLineOption playableOption(QStringLiteral("selftest-media"),
        QStringLiteral("Autotest : média censé être lisible (option répétable)."), QStringLiteral("fichier"));
    const QCommandLineOption rejectedOption(QStringLiteral("selftest-reject"),
        QStringLiteral("Autotest : média censé être refusé proprement (option répétable)."), QStringLiteral("fichier"));
    const QCommandLineOption fullscreenOption(QStringLiteral("selftest-fullscreen"),
        QStringLiteral("Autotest : essaie les deux modes plein écran sur l'écran cible."));
    const QCommandLineOption hotplugOption(QStringLiteral("selftest-hotplug"),
        QStringLiteral("Autotest : attend <secondes> un débranchement puis un retour de l'écran cible."), QStringLiteral("secondes"));
    const QCommandLineOption obsPortOption(QStringLiteral("selftest-obs-port"),
        QStringLiteral("Autotest : teste la connexion OBS WebSocket sur 127.0.0.1:<port>."), QStringLiteral("port"));
    const QCommandLineOption obsPasswordOption(QStringLiteral("selftest-obs-password"),
        QStringLiteral("Autotest : mot de passe OBS WebSocket (jamais journalisé)."), QStringLiteral("mot-de-passe"));

    parser.addOptions({ capabilitiesOption, probeOption, selftestOption, screenOption, playableOption, rejectedOption,
                        fullscreenOption, hotplugOption, obsPortOption, obsPasswordOption });
    parser.process(app);

    // --- Modes ligne de commande, sans interface ------------------------------
    if (parser.isSet(capabilitiesOption)) {
        const MediaCapabilities capabilities;
        QTextStream(stdout) << QJsonDocument(capabilities.toJson()).toJson(QJsonDocument::Indented);
        return 0;
    }

    if (parser.isSet(probeOption)) {
        const MediaProbeResult result = MediaProbe::probeBlocking(MediaLab::toUrl(parser.value(probeOption)));
        QTextStream(stdout) << QJsonDocument(result.toJson()).toJson(QJsonDocument::Indented);
        return result.ok ? 0 : 1;
    }

    // --- Services de la régie ---------------------------------------------------
    // Déclarés avant le moteur QML : ils lui survivent à la fermeture.
    Journal journal;
    journal.openLogFile(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/journaux"));
    logInfo(QStringLiteral("application"),
            QStringLiteral("Lyne Studio %1 démarré — Qt %2, %3 (%4). Aucun service cloud requis.")
                .arg(QGuiApplication::applicationVersion(), QString::fromLatin1(qVersion()),
                     QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));

    AppInfo appInfo;
    ScreenManager screens;
    LiveState live;
    MediaEngine media;
    MediaCapabilities capabilities;
    MediaLab mediaLab;
    SerialPortScanner serialPorts;
    LocalControlServer control(&live);
    ObsWebSocketAdapter obs;

    QQmlApplicationEngine engine;
    OutputController output(&engine, &screens);

    const char *uri = "Lyne.Backend";
    qmlRegisterSingletonInstance(uri, 1, 0, "AppInfo", &appInfo);
    qmlRegisterSingletonInstance(uri, 1, 0, "Journal", &journal);
    qmlRegisterSingletonInstance(uri, 1, 0, "ScreenManager", &screens);
    qmlRegisterSingletonInstance(uri, 1, 0, "OutputController", &output);
    qmlRegisterSingletonInstance(uri, 1, 0, "LiveState", &live);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaEngine", &media);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaCapabilities", &capabilities);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaLab", &mediaLab);
    qmlRegisterSingletonInstance(uri, 1, 0, "SerialPorts", &serialPorts);
    qmlRegisterSingletonInstance(uri, 1, 0, "ControlServer", &control);
    qmlRegisterSingletonInstance(uri, 1, 0, "ObsAdapter", &obs);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Lyne.Studio", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    output.setControlWindow(mainWindow);

    serialPorts.refresh();
    serialPorts.setAutoRefresh(true);

    // --- Autotest ------------------------------------------------------------------
    if (parser.isSet(selftestOption)) {
        SelfTest::Options options;
        options.outputDir = parser.value(selftestOption);
        options.screenFilter = parser.value(screenOption);
        options.playableMedia = parser.values(playableOption);
        options.rejectedMedia = parser.values(rejectedOption);
        options.fullscreen = parser.isSet(fullscreenOption);
        options.hotplugSeconds = parser.value(hotplugOption).toInt();
        options.obsPort = parser.value(obsPortOption).toInt();
        options.obsPassword = parser.value(obsPasswordOption);

        SelfTest::Context context;
        context.mainWindow = mainWindow;
        context.screens = &screens;
        context.output = &output;
        context.live = &live;
        context.media = &media;
        context.capabilities = &capabilities;
        context.serialPorts = &serialPorts;
        context.control = &control;
        context.obs = &obs;

        auto *selfTest = new SelfTest(context, options, &app);
        QTimer::singleShot(800, selfTest, &SelfTest::run);
    }

    return app.exec();
}
