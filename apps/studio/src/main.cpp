#include "app/StudioController.h"
#include "control/LocalControlServer.h"
#include "control/QrImageProvider.h"
#include "control/RemoteHttpServer.h"
#include "core/AppInfo.h"
#include "core/Journal.h"
#include "core/ShortcutSettings.h"
#include "core/SystemMonitor.h"
#include "core/VariantListModel.h"
#include "data/Library.h"
#include "hardware/SerialPortScanner.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"
#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaLab.h"
#include "media/MediaProbe.h"
#include "outputs/OutputController.h"
#include "outputs/ScreenConfig.h"
#include "outputs/ScreenManager.h"
#include "outputs/StageDisplay.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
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
    parser.setApplicationDescription(QStringLiteral("Lyne Studio — régie de présentation audiovisuelle en direct."));
    parser.addHelpOption();
    parser.addVersionOption();

    const QCommandLineOption dataDirOption(QStringLiteral("data-dir"),
        QStringLiteral("Dossier de la bibliothèque locale (défaut : dossier de données de l'application)."), QStringLiteral("dossier"));
    const QCommandLineOption capabilitiesOption(QStringLiteral("capabilities"),
        QStringLiteral("Affiche en JSON ce que le backend multimédia de ce poste déclare décoder, puis quitte."));
    const QCommandLineOption probeOption(QStringLiteral("probe"),
        QStringLiteral("Teste le décodage d'un fichier, affiche le résultat en JSON, puis quitte."), QStringLiteral("fichier"));
    const QCommandLineOption selftestOption(QStringLiteral("selftest"),
        QStringLiteral("Lance l'autotest de bout en bout dans une bibliothèque temporaire ; captures et rapport.json dans <dossier>."),
        QStringLiteral("dossier"));
    const QCommandLineOption screenOption(QStringLiteral("selftest-screen"),
        QStringLiteral("Autotest : nom (ou partie du nom) de l'écran de sortie. Défaut : écran principal."), QStringLiteral("nom"));
    const QCommandLineOption stageScreenOption(QStringLiteral("selftest-stage-screen"),
        QStringLiteral("Autotest : nom (ou partie du nom) de l'écran du retour scène. Défaut : aucun."), QStringLiteral("nom"));
    const QCommandLineOption samplesOption(QStringLiteral("selftest-samples"),
        QStringLiteral("Autotest : dossier des fichiers d'essai (samples)."), QStringLiteral("dossier"));
    const QCommandLineOption hotplugOption(QStringLiteral("selftest-hotplug"),
        QStringLiteral("Autotest : attend <secondes> un débranchement puis un retour de l'écran de sortie."), QStringLiteral("secondes"));
    const QCommandLineOption obsPortOption(QStringLiteral("selftest-obs-port"),
        QStringLiteral("Autotest : teste la connexion OBS WebSocket sur 127.0.0.1:<port>."), QStringLiteral("port"));
    const QCommandLineOption obsPasswordOption(QStringLiteral("selftest-obs-password"),
        QStringLiteral("Autotest : mot de passe OBS WebSocket (jamais journalisé)."), QStringLiteral("mot-de-passe"));
    const QCommandLineOption phaseOption(QStringLiteral("selftest-phase"),
        QStringLiteral("Autotest : « all » (défaut), « prepare » (crée le service puis quitte) ou « reopen » (rouvre et vérifie)."),
        QStringLiteral("phase"), QStringLiteral("all"));

    parser.addOptions({ dataDirOption, capabilitiesOption, probeOption, selftestOption, screenOption, stageScreenOption, samplesOption,
                        hotplugOption, obsPortOption, obsPasswordOption, phaseOption });
    parser.process(app);

    // --- Modes ligne de commande, sans interface ----------------------------------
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

    const bool selfTesting = parser.isSet(selftestOption);
    const QString selfTestPhase = parser.value(phaseOption);
    const QString appData = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);

    // L'autotest travaille dans sa propre bibliothèque : il ne touche jamais
    // aux contenus réels de l'organisation.
    QString dataDir = appData + QStringLiteral("/bibliotheque");
    if (parser.isSet(dataDirOption))
        dataDir = parser.value(dataDirOption);
    else if (selfTesting)
        dataDir = parser.value(selftestOption) + QStringLiteral("/bibliotheque");

    // --- Services de la régie : déclarés avant le moteur QML, ils lui survivent ----
    Journal journal;
    journal.openLogFile(appData + QStringLiteral("/journaux"));
    logInfo(QStringLiteral("application"),
            QStringLiteral("Lyne Studio %1 démarré — Qt %2, %3 (%4). Aucun service cloud requis.")
                .arg(QGuiApplication::applicationVersion(), QString::fromLatin1(qVersion()),
                     QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture()));

    AppInfo appInfo;
    Library library;
    if (!library.open(dataDir)) {
        appInfo.setStartupError(library.lastError());
        logError(QStringLiteral("bibliothèque"), library.lastError());
    } else {
        logInfo(QStringLiteral("bibliothèque"), QStringLiteral("Bibliothèque locale ouverte : %1").arg(dataDir));
        if (!library.database().lastBackupPath().isEmpty()) {
            logInfo(QStringLiteral("bibliothèque"),
                    QStringLiteral("Base migrée ; sauvegarde de l'ancienne version : %1").arg(library.database().lastBackupPath()));
        }
    }

    ScreenManager screens;
    MediaEngine media;
    MediaCapabilities capabilities;
    ServiceDocument document(&library);
    LiveSession live(&document, &library);
    live.setMediaEngine(&media);
    StudioController studio(&library, &document, &live);
    StageDisplay stageDisplay(&library);
    ShortcutSettings shortcuts(&library);
    SerialPortScanner serialPorts;
    RemoteHttpServer remoteHttp;
    remoteHttp.setRootDirectory(RemoteHttpServer::bundledDirectory());
    LocalControlServer control(&live, &library);
    control.setMediaEngine(&media);
    control.setHttpServer(&remoteHttp);
    ObsWebSocketAdapter obs;
    SystemMonitor monitor(dataDir);

    QQmlApplicationEngine engine;
    OutputController audienceOutput(&engine, &screens, QStringLiteral("audience"), QStringLiteral("OutputView"),
                                    QObject::tr("Sortie Assemblée"));
    OutputController stageOutput(&engine, &screens, QStringLiteral("stage"), QStringLiteral("StageView"),
                                 QObject::tr("Retour scène"));
    OutputController testOutput(&engine, &screens, QStringLiteral("test"), QStringLiteral("TestView"),
                                QObject::tr("Écran de test"));
    ScreenConfig screenConfig(&screens, &audienceOutput, &stageOutput, &testOutput, &library);

    engine.addImageProvider(QStringLiteral("qr"), new QrImageProvider);  // le moteur en devient propriétaire

    const char *uri = "Lyne.Backend";
    qmlRegisterAnonymousType<VariantListModel>(uri, 1);
    qmlRegisterAnonymousType<MediaImporter>(uri, 1);
    qmlRegisterSingletonInstance(uri, 1, 0, "AppInfo", &appInfo);
    qmlRegisterSingletonInstance(uri, 1, 0, "Journal", &journal);
    qmlRegisterSingletonInstance(uri, 1, 0, "ScreenManager", &screens);
    qmlRegisterSingletonInstance(uri, 1, 0, "Live", &live);
    qmlRegisterSingletonInstance(uri, 1, 0, "Studio", &studio);
    qmlRegisterSingletonInstance(uri, 1, 0, "AudienceOutput", &audienceOutput);
    qmlRegisterSingletonInstance(uri, 1, 0, "StageOutput", &stageOutput);
    qmlRegisterSingletonInstance(uri, 1, 0, "ScreenConfig", &screenConfig);
    qmlRegisterSingletonInstance(uri, 1, 0, "StageDisplay", &stageDisplay);
    qmlRegisterSingletonInstance(uri, 1, 0, "Shortcuts", &shortcuts);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaEngine", &media);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaCapabilities", &capabilities);
    qmlRegisterSingletonInstance(uri, 1, 0, "SerialPorts", &serialPorts);
    qmlRegisterSingletonInstance(uri, 1, 0, "ControlServer", &control);
    qmlRegisterSingletonInstance(uri, 1, 0, "ObsAdapter", &obs);
    qmlRegisterSingletonInstance(uri, 1, 0, "SystemMonitor", &monitor);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Lyne.Studio", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    audienceOutput.setControlWindow(mainWindow);
    stageOutput.setControlWindow(mainWindow);
    testOutput.setControlWindow(mainWindow);
    screenConfig.setControlWindow(mainWindow);

    serialPorts.refresh();
    serialPorts.setAutoRefresh(true);

    if (library.isOpen()) {
        stageDisplay.load();
        shortcuts.load();
        // Reprise : dernier service ouvert. La phase « reopen » de l'autotest
        // passe par ce même chemin, comme un vrai redémarrage.
        if (!selfTesting || selfTestPhase == QLatin1String("reopen"))
            studio.reopenLastService();
        if (!selfTesting)
            QTimer::singleShot(600, &screenConfig, &ScreenConfig::restoreAtStartup);
    }

    // --- Autotest ----------------------------------------------------------------------
    if (selfTesting) {
        SelfTest::Options options;
        options.outputDir = parser.value(selftestOption);
        options.screenFilter = parser.value(screenOption);
        options.stageScreenFilter = parser.value(stageScreenOption);
        options.samplesDir = parser.value(samplesOption);
        options.hotplugSeconds = parser.value(hotplugOption).toInt();
        options.obsPort = parser.value(obsPortOption).toInt();
        options.obsPassword = parser.value(obsPasswordOption);
        options.phase = selfTestPhase;

        SelfTest::Context context;
        context.mainWindow = mainWindow;
        context.library = &library;
        context.document = &document;
        context.live = &live;
        context.studio = &studio;
        context.screens = &screens;
        context.screenConfig = &screenConfig;
        context.audienceOutput = &audienceOutput;
        context.stageOutput = &stageOutput;
        context.stageDisplay = &stageDisplay;
        context.shortcuts = &shortcuts;
        context.media = &media;
        context.capabilities = &capabilities;
        context.serialPorts = &serialPorts;
        context.control = &control;
        context.obs = &obs;

        auto *selfTest = new SelfTest(context, options, &app);
        QTimer::singleShot(900, selfTest, &SelfTest::run);
    }

    return app.exec();
}
