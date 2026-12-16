#include "app/BibleDesk.h"
#include "app/CommandHelp.h"
#include "app/ContentCatalog.h"
#include "app/StudioController.h"
#include "cloud/CloudSync.h"
#include "cloud/HttpCloudBackend.h"
#include "cloud/InstallationKey.h"
#include "control/LocalControlServer.h"
#include "control/QrImageProvider.h"
#include "control/RemoteHttpServer.h"
#include "core/AppInfo.h"
#include "core/DisplayAwake.h"
#include "core/PowerAssertion.h"
#include "core/Journal.h"
#include "core/ShortcutSettings.h"
#include "core/SystemMonitor.h"
#include "core/VariantListModel.h"
#include "app/AirStatus.h"
#include "app/KeyboardHome.h"
#include "app/RichTextTools.h"
#include "core/SceneClock.h"
#include "control/BroadcastHub.h"
#include "control/BroadcastGateway.h"
#include "media/SourcePool.h"
#include "media/BackgroundTemplates.h"
#include "media/MediaWaveform.h"
#include "presentation/SequencePlayer.h"
#include "app/PresentationImporter.h"
#include "data/Library.h"
#include "hardware/SerialPortScanner.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"
#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaPoster.h"
#include "media/MediaLab.h"
#include "media/MediaProbe.h"
#include "outputs/NativeWindowTools.h"
#include "outputs/OutputController.h"
#include "outputs/OutputMirror.h"
#include "outputs/OutputTap.h"
#include "outputs/ScreenConfig.h"
#include "outputs/ScreenManager.h"
#include "outputs/StageDisplay.h"
#include "presentation/LiveSession.h"
#include "presentation/MotionGuard.h"
#include "presentation/ServiceDocument.h"
#include "selftest/SelfTest.h"

#include <QCommandLineParser>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUdpSocket>
#include <QTcpServer>

#include <memory>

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
        QStringLiteral("Autotest : « all » (défaut), « prepare » (crée le service puis quitte), « reopen » (rouvre et vérifie après un arrêt brutal, puis se ferme normalement), « reopen-closed » (vérifie après cette fermeture normale), "
                       "« cloud » (Lyne Admin seulement) ou « interface » (parcours de la régie par de vrais clics)."),
        QStringLiteral("phase"), QStringLiteral("all"));
    const QCommandLineOption apiUrlOption(QStringLiteral("selftest-api-url"),
        QStringLiteral("Autotest : adresse d'une API Lyne Admin d'essai. Le mot de passe du compte est lu dans LYNE_E2E_PASSWORD."),
        QStringLiteral("adresse"));
    const QCommandLineOption apiEmailOption(QStringLiteral("selftest-api-email"),
        QStringLiteral("Autotest : adresse e-mail du compte d'essai de l'API."), QStringLiteral("e-mail"));

    const QCommandLineOption awakeOption(QStringLiteral("check-display-awake"),
        QStringLiteral("Diagnostic : garde les écrans allumés pendant <secondes>, comme pendant un direct, puis dit en JSON si l'écran "
                       "est resté allumé au-delà de son délai de veille. Ne touchez ni au clavier ni à la souris pendant la mesure."),
        QStringLiteral("secondes"));

    parser.addOptions({ dataDirOption, capabilitiesOption, probeOption, selftestOption, screenOption, stageScreenOption, samplesOption,
                        hotplugOption, obsPortOption, obsPasswordOption, phaseOption, apiUrlOption, apiEmailOption, awakeOption });
    parser.process(app);

    // --- Modes ligne de commande, sans interface ----------------------------------
    if (parser.isSet(capabilitiesOption)) {
        const MediaCapabilities capabilities;
        QTextStream(stdout) << QJsonDocument(capabilities.toJson()).toJson(QJsonDocument::Indented);
        return 0;
    }
    if (parser.isSet(awakeOption)) {
        const int seconds = qBound(10, parser.value(awakeOption).toInt(), 3600);
        // Délai de veille de l'écran réglé sur ce poste, en minutes (0 : jamais).
        int sleepMinutes = -1;
        {
            QProcess pmset;
            pmset.start(QStringLiteral("/usr/bin/pmset"), { QStringLiteral("-g") });
            if (pmset.waitForFinished(5000)) {
                const auto match = QRegularExpression(QStringLiteral("displaysleep\\s+(\\d+)")).match(QString::fromUtf8(pmset.readAllStandardOutput()));
                if (match.hasMatch())
                    sleepMinutes = match.captured(1).toInt();
            }
        }
        const bool asleepAtStart = native::isMainDisplayAsleep();
        const double idleAtStart = native::secondsSinceUserInput();
        DisplayAwake awake;
        awake.setNeeded(true);   // comme à l'ouverture d'une sortie : maintien demandé, écrans rallumés au besoin
        // Laisse au système le temps de rallumer l'écran s'il était en veille.
        bool awakeAfterRequest = !native::isMainDisplayAsleep();
        for (int i = 0; i < 20 && !awakeAfterRequest; ++i) {
            QThread::msleep(500);
            QCoreApplication::processEvents();
            awakeAfterRequest = !native::isMainDisplayAsleep();
        }
        double longestIdle = 0;
        double idleWhenItSlept = -1;
        bool slept = false;
        QElapsedTimer clock;
        clock.start();
        while (awakeAfterRequest && clock.elapsed() < qint64(seconds) * 1000) {
            QThread::msleep(1000);
            QCoreApplication::processEvents();
            const double idle = native::secondsSinceUserInput();
            if (native::isMainDisplayAsleep()) {
                if (!slept)
                    idleWhenItSlept = idle;
                slept = true;
            } else {
                longestIdle = qMax(longestIdle, idle);
            }
        }
        const bool held = awake.isActive();
        // Probant seulement si l'inactivité a réellement dépassé le délai de veille pendant la mesure.
        const bool outlasted = sleepMinutes > 0 && longestIdle > sleepMinutes * 60 + 20;
        const bool conclusive = !held || !awakeAfterRequest || slept || outlasted;
        QString verdict;
        if (!held)
            verdict = QStringLiteral("La demande n'a pas été acceptée par le système : la veille n'est pas empêchée.");
        else if (!awakeAfterRequest)
            verdict = QStringLiteral("L'écran était en veille et ne s'est pas rallumé à la demande.");
        else if (slept)
            verdict = QStringLiteral("L'écran s'est éteint pendant la mesure, malgré la demande.");
        else if (outlasted)
            verdict = asleepAtStart ? QStringLiteral("L'écran, en veille au départ, s'est rallumé puis est resté allumé au-delà de son délai de veille.")
                                    : QStringLiteral("L'écran est resté allumé au-delà de son délai de veille.");
        else
            verdict = QStringLiteral("Non probant : l'inactivité n'a pas dépassé le délai de veille pendant la mesure.");
        const QJsonObject report {
            { QStringLiteral("supported"), awake.isSupported() },
            { QStringLiteral("assertionHeld"), held },
            { QStringLiteral("measuredSeconds"), seconds },
            { QStringLiteral("displaySleepMinutes"), sleepMinutes },
            { QStringLiteral("displayAsleepAtStart"), asleepAtStart },
            { QStringLiteral("idleSecondsAtStart"), qRound(idleAtStart) },
            { QStringLiteral("displayOnAfterRequest"), awakeAfterRequest },
            { QStringLiteral("longestIdleSecondsWithDisplayOn"), qRound(longestIdle) },
            { QStringLiteral("displayWentToSleepDuringMeasure"), slept },
            { QStringLiteral("idleSecondsWhenItSlept"), qRound(idleWhenItSlept) },
            { QStringLiteral("conclusive"), conclusive },
            { QStringLiteral("verdict"), verdict },
        };
        QTextStream(stdout) << QJsonDocument(report).toJson(QJsonDocument::Indented);
        return held && awakeAfterRequest && !slept ? 0 : 1;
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
    // Lecteur d'aperçu de la bibliothèque : même moteur que le direct, mais jamais branché sur une sortie,
    // et muet tant que l'opérateur ne demande pas le son.
    MediaEngine previewMedia;
    previewMedia.setMuted(true);
    previewMedia.setLogCategory(QStringLiteral("aperçu"));
    MediaCapabilities capabilities;
    ServiceDocument document(&library);
    LiveSession live(&document, &library);
    live.setMediaEngine(&media);
    // Séquences de montage : le lecteur du programme (ce que voient les sorties) et celui de l'aperçu (préparer
    // sans diffuser, sans son tant qu'on ne le demande pas).
    RichTextTools richText;   // l'éditeur de texte mis en forme de l'inspecteur
    SequencePlayer programSequence;
    SequencePlayer previewSequence;
    previewSequence.setLogCategory(QStringLiteral("aperçu"));
    previewSequence.setAudible(false);
    live.setSequencePlayer(&programSequence);
    StudioController studio(&library, &document, &live);
    BibleDesk bible(&library, &studio, &live);
    MotionGuard motion(&library);
    ContentCatalog catalog(&library, &studio, &document, &live);
    // Import des présentations PowerPoint : analyse, rapport, import modifiable ou aplati.
    PresentationImporter presentations(&library, &studio);
    StageDisplay stageDisplay(&library);
    ShortcutSettings shortcuts(&library);
    SerialPortScanner serialPorts;
    RemoteHttpServer remoteHttp;
    remoteHttp.setRootDirectory(RemoteHttpServer::bundledDirectory());
    LocalControlServer control(&live, &library);

    // Synchronisation avec Lyne Admin : facultative, jamais sur le chemin du direct.
    // La clé du poste vit dans le Trousseau de la session ; l'autotest, lui, n'y
    // touche jamais et travaille dans un trousseau à part.
    std::unique_ptr<InstallationKeyStore> keyStore;
    if (selfTesting) {
        keyStore = InstallationKeyStore::temporaryKeychain(parser.value(selftestOption) + QStringLiteral("/essai.keychain"));
        if (!keyStore)
            keyStore = InstallationKeyStore::memory();
    } else {
        keyStore = InstallationKeyStore::system();
    }
    HttpCloudBackend cloudBackend(keyStore.get());
    CloudSync cloud(&library, &document, &cloudBackend, keyStore.get());
    cloud.setOnAirProbe([&live] { return live.isOnAir(); });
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
    // L'espace Bible dit à quelle taille le texte sera vu : sur l'écran où l'Assemblée est ouverte, sinon sur
    // celui que la configuration lui attribue.
    bible.setOutputProbe([&screens, &audienceOutput, &screenConfig] {
        const QString id = audienceOutput.isActive() ? audienceOutput.targetScreenId() : screenConfig.appliedScreenFor(QStringLiteral("audience"));
        const ScreenInfo info = id.isEmpty() ? ScreenInfo() : screens.infoById(id);
        return info.id.isEmpty() ? BibleDesk::OutputScreen() : BibleDesk::OutputScreen { info.name, info.pixelSize };
    });

    // L'état d'antenne : une seule lecture du programme, des sorties et de l'encodeur. Les étiquettes du
    // déroulé, les moniteurs, les puces, la barre d'état, le journal et la télécommande disent tous ce qu'il dit.
    // Une caméra en base envoie-t-elle des images ? Le pool des sources le sait ; il est créé plus bas.
    std::function<int(const QString &)> cameraDelivering;
    AirStatus air([&] {
        AirInputs in;
        // Les deux scènes en mots, et le signal réel de la sortie Salle (U2).
        const auto airScene = [&](const Scene &scene) {
            const LiveSession::SceneWords words = live.describe(scene);
            AirScene described;
            described.base = words.base;
            described.kind = words.kind;
            described.overlays = words.overlays;
            if (!words.cameraSource.isEmpty() && cameraDelivering)
                described.delivering = cameraDelivering(words.cameraSource);
            return described;
        };
        in.live = airScene(live.liveScene());
        in.preview = airScene(live.previewScene());
        in.roomRate = audienceOutput.tap()->isWatching() ? audienceOutput.tap()->renderRate() : -1;
        in.roomLines = audienceOutput.tap()->sourceSize().height();
        // Les annonces passent sur les sorties même sans rien au programme : la salle voit du contenu.
        in.programLoaded = live.isOnAir() || live.isAnnouncementsOn();
        in.rehearsal = live.isRehearsal();
        in.black = live.isBlack();
        in.safety = live.isSafety();
        in.programSince = live.programSince();
        in.programTitle = live.liveSlideLabel().isEmpty() ? live.liveItemTitle()
                                                          : live.liveItemTitle() + QStringLiteral(" — ") + live.liveSlideLabel();
        if (live.isAnnouncementsOn())
            in.programTitle = QCoreApplication::translate("main", "Annonces — %1").arg(live.announcementLabel());
        // Une caméra (ou un média) en base est au programme comme une diapositive : la salle la voit. Sans cela, l'antenne
        // disait « EN ATTENTE » et « rien au programme » pendant qu'une caméra passait (essai réel du 16 décembre 2026).
        if (in.live.kind == QLatin1String("camera") || in.live.kind == QLatin1String("image")
            || (in.live.kind == QLatin1String("video") && !live.isOnAir())) {
            in.programLoaded = true;
            in.programTitle = in.live.base;
        }
        in.room = audienceOutput.stateKey();
        in.roomScreen = audienceOutput.targetScreenName();
        in.roomDetail = audienceOutput.statusText();
        in.stage = stageOutput.stateKey();
        in.stageScreen = stageOutput.targetScreenName();
        in.encoderLinked = obs.isConnected();
        in.encoderFailed = obs.connectionName() == QLatin1String("failed");
        in.streamKnown = obs.isStreamKnown();
        in.streamActive = obs.isStreamActive();
        in.simulator = obs.isSimulator();
        in.streamTimecode = obs.streamTimecode();
        in.encoderName = obs.displayName();
        return in;
    });
    QObject::connect(&live, &LiveSession::changed, &air, &AirStatus::refresh);
    QObject::connect(&audienceOutput, &OutputController::stateChanged, &air, &AirStatus::refresh);
    QObject::connect(&stageOutput, &OutputController::stateChanged, &air, &AirStatus::refresh);
    QObject::connect(&obs, &DeviceAdapter::connectionChanged, &air, &AirStatus::refresh);
    QObject::connect(&obs, &DeviceAdapter::infoChanged, &air, &AirStatus::refresh);
    QObject::connect(&obs, &ObsWebSocketAdapter::statusChanged, &air, &AirStatus::refresh);
    QObject::connect(audienceOutput.tap(), &OutputTap::rateChanged, &air, &AirStatus::refresh);
    // Une caméra qui cesse d'envoyer ne prévient pas : l'état d'antenne se relit chaque seconde (il ne signale
    // un changement que si ce qu'il dit change).
    QTimer airPulse;
    airPulse.setInterval(1000);
    QObject::connect(&airPulse, &QTimer::timeout, &air, &AirStatus::refresh);
    airPulse.start();
    air.refresh();
    control.setAirStatus(&air);

    // Écrans gardés allumés tant qu'une sortie est ouverte ou qu'un service est à l'antenne ;
    // au repos, le poste retrouve sa mise en veille habituelle.
    DisplayAwake displayAwake;
    const auto updateDisplayAwake = [&] {
        displayAwake.setNeeded(audienceOutput.isActive() || stageOutput.isActive() || testOutput.isActive() || live.isOnAir());
    };
    QObject::connect(&audienceOutput, &OutputController::stateChanged, &displayAwake, updateDisplayAwake);
    QObject::connect(&stageOutput, &OutputController::stateChanged, &displayAwake, updateDisplayAwake);
    QObject::connect(&testOutput, &OutputController::stateChanged, &displayAwake, updateDisplayAwake);
    QObject::connect(&live, &LiveSession::changed, &displayAwake, updateDisplayAwake);

    engine.addImageProvider(QStringLiteral("qr"), new QrImageProvider);  // le moteur en devient propriétaire
    // Vignettes des vidéos, gardées à côté de la bibliothèque du poste.
    engine.addImageProvider(QStringLiteral("poster"), new MediaPosterProvider(dataDir + QStringLiteral("/vignettes")));
    engine.addImageProvider(QStringLiteral("waveform"), new MediaWaveformProvider);
    engine.addImageProvider(QStringLiteral("lynebg"), new BackgroundTemplateProvider);   // galerie des fonds Lyne
    CommandHelp commandHelp;

    const char *uri = "Lyne.Backend";
    qmlRegisterAnonymousType<VariantListModel>(uri, 1);
    qmlRegisterAnonymousType<MediaImporter>(uri, 1);
    qmlRegisterAnonymousType<OutputTap>(uri, 1);
    qmlRegisterType<OutputMirror>(uri, 1, 0, "OutputMirror");
    qmlRegisterSingletonInstance(uri, 1, 0, "AppInfo", &appInfo);
    qmlRegisterSingletonInstance(uri, 1, 0, "Journal", &journal);
    qmlRegisterSingletonInstance(uri, 1, 0, "ScreenManager", &screens);
    qmlRegisterSingletonInstance(uri, 1, 0, "Live", &live);
    qmlRegisterSingletonInstance(uri, 1, 0, "Air", &air);
    qmlRegisterSingletonInstance(uri, 1, 0, "Studio", &studio);
    qmlRegisterSingletonInstance(uri, 1, 0, "Bible", &bible);
    qmlRegisterSingletonInstance(uri, 1, 0, "Motion", &motion);
    qmlRegisterSingletonInstance(uri, 1, 0, "Catalog", &catalog);
    qmlRegisterSingletonInstance(uri, 1, 0, "Presentations", &presentations);
    qmlRegisterSingletonInstance(uri, 1, 0, "AudienceOutput", &audienceOutput);
    qmlRegisterSingletonInstance(uri, 1, 0, "StageOutput", &stageOutput);
    qmlRegisterSingletonInstance(uri, 1, 0, "TestOutput", &testOutput);
    qmlRegisterSingletonInstance(uri, 1, 0, "ScreenConfig", &screenConfig);
    qmlRegisterSingletonInstance(uri, 1, 0, "StageDisplay", &stageDisplay);
    qmlRegisterSingletonInstance(uri, 1, 0, "Shortcuts", &shortcuts);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaEngine", &media);
    qmlRegisterSingletonInstance(uri, 1, 0, "PreviewEngine", &previewMedia);
    qmlRegisterSingletonInstance(uri, 1, 0, "ProgramSequence", &programSequence);
    qmlRegisterSingletonInstance(uri, 1, 0, "RichText", &richText);
    SceneClock sceneClock;
    qmlRegisterSingletonInstance(uri, 1, 0, "SceneClock", &sceneClock);
    // Les vidéos du direct autres que le média du programme (incrustations) : un lecteur par fichier, partagé.
    SourcePool sourcePool;
    cameraDelivering = [&sourcePool](const QString &source) { return sourcePool.deliveringOf(QUrl(source)); };
    QObject::connect(&sourcePool, &SourcePool::statesChanged, &air, &AirStatus::refresh);
    // Le son de l'incrustation : la session dit laquelle (à l'antenne, son activé), le pool l'applique à son lecteur.
    const auto routePipAudio = [&live, &sourcePool] { sourcePool.setAudible(live.pipAudibleSource(), live.pipVolume()); };
    QObject::connect(&live, &LiveSession::changed, &sourcePool, routePipAudio);
    routePipAudio();
    qmlRegisterSingletonInstance(uri, 1, 0, "Sources", &sourcePool);
    live.setCameraDirectory(&sourcePool);   // les caméras du poste (et l'autorisation de macOS)
    sourcePool.setLibrary(&library);        // les téléphones en SRT configurés : leur écoute s'ouvre
    qmlRegisterSingletonInstance(uri, 1, 0, "PreviewSequence", &previewSequence);
    qmlRegisterSingletonInstance(uri, 1, 0, "MediaCapabilities", &capabilities);
    qmlRegisterSingletonInstance(uri, 1, 0, "SerialPorts", &serialPorts);
    qmlRegisterSingletonInstance(uri, 1, 0, "ControlServer", &control);
    // Lyne Broadcast : téléphones appairés par QR ; tally d'après les scènes LIVE et PREVIEW de la régie.
    BroadcastHub broadcastHub(&library);
    broadcastHub.setTallySource([&live](const QString &source) {
        const auto uses = [&source](const Scene &scene) {
            if (scene.base.kind == SceneBase::Kind::Camera && scene.base.deviceId == source && !scene.mediaCleared)
                return true;
            const SceneOverlay *pip = scene.overlay(Scenes::kPipId);
            const QJsonObject from = pip ? pip->params.value(QStringLiteral("source")).toObject() : QJsonObject {};
            return pip && pip->on && from.value(QStringLiteral("kind")).toString() == QLatin1String("camera")
                   && from.value(QStringLiteral("deviceId")).toString() == source;
        };
        if (uses(live.liveScene()))
            return QStringLiteral("program");
        return uses(live.previewScene()) ? QStringLiteral("preview") : QStringLiteral("off");
    });
    QObject::connect(&live, &LiveSession::changed, &broadcastHub, &BroadcastHub::refreshTally);
    // Passerelle vidéo (MediaMTX) : un accès par téléphone appairé ; Lyne relit chacun en SRT, comme une caméra.
    BroadcastGateway broadcastGateway(dataDir + QStringLiteral("/broadcast-gateway"));
    if (selfTesting) {
        // Essais : des ports libres, pour ne jamais gêner une Lyne ouverte sur ce poste (elle tient 8889, 8189, 8890).
        BroadcastGateway::Ports ports;
        QTcpServer tcp;
        tcp.listen(QHostAddress::Any, 0);
        ports.webrtc = tcp.serverPort();
        QUdpSocket ice;
        ice.bind(QHostAddress::Any, 0);
        ports.iceUdp = ice.localPort();
        QUdpSocket srt;
        srt.bind(QHostAddress::LocalHost, 0);
        ports.srt = srt.localPort();
        broadcastGateway.setPorts(ports);
    }
    broadcastHub.setIngestProvider([&broadcastGateway](const QString &phoneId) {
        return broadcastGateway.isRunning() ? broadcastGateway.ingestFor(phoneId, BroadcastHub::lanAddress()) : QJsonObject {};
    });
    const auto syncGateway = [&broadcastHub, &broadcastGateway, &sourcePool] {
        const QList<BroadcastHub::Phone> phones = broadcastHub.pairedPhones();
        // La passerelle WebRTC ne sert qu'aux téléphones qui ne savent pas envoyer en SRT (iPhone pour l'instant).
        QList<BroadcastHub::Phone> viaGateway;
        for (const BroadcastHub::Phone &phone : phones)
            if (phone.transport != QLatin1String("srt"))
                viaGateway.append(phone);
        QString certificate;
        QString privateKey;
        if (!viaGateway.isEmpty() && broadcastHub.tlsFiles(&certificate, &privateKey))
            broadcastGateway.setTls(certificate, privateKey);
        broadcastGateway.apply(viaGateway);
        QList<SourcePool::BroadcastSource> sources;
        for (const BroadcastHub::Phone &phone : phones) {
            if (phone.transport == QLatin1String("srt"))
                sources.append({ BroadcastHub::sourceIdOf(phone.id), phone.name, QStringLiteral("srt://0.0.0.0:%1").arg(phone.srtPort), phone.srtPassphrase });
            else if (broadcastGateway.isRunning())
                sources.append({ BroadcastHub::sourceIdOf(phone.id), phone.name, broadcastGateway.readUrl(phone.id), QString() });
        }
        sourcePool.setBroadcastSources(sources);
    };
    QObject::connect(&broadcastHub, &BroadcastHub::pairingsChanged, &broadcastGateway, syncGateway);
    syncGateway();
    if (!broadcastHub.pairedPhones().isEmpty())
        broadcastHub.start();
    qmlRegisterSingletonInstance(uri, 1, 0, "BroadcastGateway", &broadcastGateway);
    qmlRegisterSingletonInstance(uri, 1, 0, "Broadcast", &broadcastHub);
    qmlRegisterSingletonInstance(uri, 1, 0, "Cloud", &cloud);
    qmlRegisterSingletonInstance(uri, 1, 0, "DisplayAwake", &displayAwake);
    qmlRegisterSingletonInstance(uri, 1, 0, "ObsAdapter", &obs);
    qmlRegisterSingletonInstance(uri, 1, 0, "SystemMonitor", &monitor);
    qmlRegisterSingletonInstance(uri, 1, 0, "CommandHelp", &commandHelp);

    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app,
                     [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.loadFromModule("Lyne.Studio", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;

    auto *mainWindow = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
    KeyboardHome keyboardHome(mainWindow, mainWindow ? mainWindow->findChild<QQuickItem *>(QStringLiteral("keyboardHome")) : nullptr);
    commandHelp.watch(mainWindow);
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
        if (!selfTesting || selfTestPhase == QLatin1String("reopen") || selfTestPhase == QLatin1String("reopen-closed"))
            studio.reopenLastService();
        if (!selfTesting) {
            QTimer::singleShot(600, &screenConfig, &ScreenConfig::restoreAtStartup);
            cloud.start();   // reprend la file d'envoi laissée à l'arrêt, s'il y en a une
        }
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
        options.apiUrl = parser.value(apiUrlOption);
        options.apiEmail = parser.value(apiEmailOption);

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
        context.sources = &sourcePool;
        context.capabilities = &capabilities;
        context.serialPorts = &serialPorts;
        context.control = &control;
        context.broadcast = &broadcastHub;
        context.cloud = &cloud;
        context.displayAwake = &displayAwake;
        context.motion = &motion;
        context.air = &air;
        context.preview = &previewMedia;
        context.presentations = &presentations;
        context.programSequence = &programSequence;
        context.previewSequence = &previewSequence;
        context.obs = &obs;

        auto *selfTest = new SelfTest(context, options, &app);
        QTimer::singleShot(900, selfTest, &SelfTest::run);
    }

    return app.exec();
}
