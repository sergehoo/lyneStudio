#include "selftest/SelfTest.h"

#include "app/AirStatus.h"
#include "app/PresentationImporter.h"
#include "app/StudioController.h"
#include "cloud/CloudSync.h"
#include "control/LocalControlServer.h"
#include "core/EcdsaP256.h"
#include "core/DisplayAwake.h"
#include "core/Journal.h"
#include "core/PowerAssertion.h"
#include "core/ShortcutSettings.h"
#include "data/Library.h"
#include "hardware/SerialPortScanner.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"
#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "content/BuiltinThemes.h"
#include "core/MainThreadWatchdog.h"
#include "core/CameraDirectory.h"
#include "core/SceneClock.h"
#include "media/SourcePool.h"
#include "outputs/FrameClock.h"
#include "outputs/NativeWindowTools.h"
#include "outputs/OutputController.h"
#include "outputs/OutputTap.h"
#include "outputs/ScreenConfig.h"
#include "outputs/ScreenManager.h"
#include "outputs/StageDisplay.h"
#include "presentation/LiveSession.h"
#include "presentation/MotionGuard.h"
#include "presentation/SequencePlayer.h"
#include "presentation/ServiceDocument.h"

#include <atomic>
#include <cmath>
#include <cstdlib>
#include <sys/resource.h>
#include <vector>
#include <mutex>
#include <memory>
#include <QJsonArray>
#include <QQuickItemGrabResult>
#include <QQuickItem>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QPointer>
#include <QFile>
#include <QFileInfo>
#include <QUdpSocket>
#include <QStandardPaths>
#include <QImage>
#include <QJsonDocument>
#include <QProcess>
#include <QQuickView>
#include <QQuickWindow>
#include <QScreen>
#include <QSysInfo>
#include <QTcpSocket>
#include <QTextStream>
#include <QThread>
#include <QUuid>
#include <QWebSocket>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <functional>
#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace lyne {

namespace {

QTextStream &out()
{
    static QTextStream stream(stdout);
    return stream;
}

bool waitUntil(const std::function<bool()> &condition, int timeoutMs)
{
    QElapsedTimer clock;
    clock.start();
    while (!condition()) {
        if (clock.elapsed() >= timeoutMs)
            return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QThread::msleep(2);
    }
    return true;
}

void pump(int milliseconds)
{
    waitUntil([] { return false; }, milliseconds);
}

QString rectText(const QRect &rect)
{
    return QStringLiteral("%1,%2 %3x%4").arg(rect.x()).arg(rect.y()).arg(rect.width()).arg(rect.height());
}

// Luminosité maximale relevée sur une grille de points, bords exclus : sert
// à distinguer un écran noir d'un contenu affiché.
int brightest(const QImage &image)
{
    constexpr int kGrid = 32;
    int peak = 0;
    for (int gy = 1; gy < kGrid; ++gy) {
        for (int gx = 1; gx < kGrid; ++gx) {
            const QRgb pixel = image.pixel(image.width() * gx / kGrid, image.height() * gy / kGrid);
            peak = qMax(peak, qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel))));
        }
    }
    return peak;
}

// Écart moyen entre deux captures ramenées à la même petite taille (0 : identiques).
double difference(const QImage &a, const QImage &b)
{
    if (a.isNull() || b.isNull())
        return 255.0;
    const QSize size(96, 54);
    const QImage left = a.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    const QImage right = b.scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_RGB32);
    double sum = 0.0;
    for (int y = 0; y < size.height(); ++y) {
        for (int x = 0; x < size.width(); ++x) {
            const QRgb p = left.pixel(x, y);
            const QRgb q = right.pixel(x, y);
            sum += qAbs(qRed(p) - qRed(q)) + qAbs(qGreen(p) - qGreen(q)) + qAbs(qBlue(p) - qBlue(q));
        }
    }
    return sum / (size.width() * size.height() * 3.0);
}

QByteArray fileHash(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&file);
    return hash.result().toHex();
}

QStringList kindsOf(const Service &service)
{
    QStringList kinds;
    for (const ServiceItem &item : service.items)
        kinds << item.kind;
    return kinds;
}

constexpr int kBlackThreshold = 10;
constexpr int kContentThreshold = 60;
constexpr double kSameImage = 1.0;       // au plus : deux captures identiques
constexpr double kDifferentImage = 4.0;  // au moins : deux contenus différents

} // namespace

SelfTest::SelfTest(const Context &context, const Options &options, QObject *parent)
    : QObject(parent)
    , m_ctx(context)
    , m_options(options)
{
}

void SelfTest::record(const QString &name, bool ok, const QJsonObject &details)
{
    if (!ok)
        ++m_failures;
    m_steps.append(QJsonObject { { QStringLiteral("name"), name }, { QStringLiteral("ok"), ok }, { QStringLiteral("details"), details } });
    out() << (ok ? "[OK]    " : "[ÉCHEC] ") << name << '\n' << Qt::flush;
}

void SelfTest::skip(const QString &name, const QString &reason)
{
    m_skipped.append(QJsonObject { { QStringLiteral("name"), name }, { QStringLiteral("reason"), reason } });
    out() << "[NON ESSAYÉ] " << name << " — " << reason << '\n' << Qt::flush;
}

double SelfTest::imageDifference(const QImage &a, const QImage &b)
{
    return difference(a, b);
}

QImage SelfTest::capture(QQuickWindow *window, const QString &fileName, QJsonObject *details)
{
    if (!window) {
        details->insert(QStringLiteral("captureError"), QStringLiteral("fenêtre absente"));
        return {};
    }
    const QImage image = window->grabWindow();
    if (image.isNull()) {
        details->insert(QStringLiteral("captureError"), QStringLiteral("capture vide"));
        return {};
    }
    if (!fileName.isEmpty()) {
        image.save(QDir(m_options.outputDir).filePath(fileName));
        details->insert(QStringLiteral("capture"), fileName);
    }
    details->insert(QStringLiteral("brightest"), brightest(image));
    return image;
}

QString SelfTest::sample(const QString &relativePath) const
{
    return QDir(m_options.samplesDir).filePath(relativePath);
}

QString SelfTest::screenIdMatching(const QString &filter) const
{
    if (filter.isEmpty())
        return {};
    const auto screens = m_ctx.screens->screens();
    for (const ScreenInfo &info : screens) {
        if (info.name.contains(filter, Qt::CaseInsensitive))
            return info.id;
    }
    return {};
}

void SelfTest::showLibraryTab(int index)
{
    if (QObject *tabs = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("libraryTabs")))
        tabs->setProperty("current", index);
    pump(350);
}

bool SelfTest::importMedia(const QString &path, bool copy, QString *mediaId, QString *message)
{
    bool done = false;
    bool success = false;
    const auto connection = connect(m_ctx.studio->importer(), &MediaImporter::finished, this,
                                    [&](bool ok, const QString &text, const QString &id) {
                                        done = true;
                                        success = ok;
                                        *message = text;
                                        *mediaId = id;
                                    });
    m_ctx.studio->importer()->importFile(QUrl::fromLocalFile(path), QStringLiteral("owned"), copy);
    waitUntil([&] { return done; }, 20000);
    disconnect(connection);
    return done && success;
}

int SelfTest::itemIndexOfKind(const QString &kind, int occurrence) const
{
    const auto &items = m_ctx.document->service().items;
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i).kind == kind && occurrence-- == 0)
            return i;
    }
    return -1;
}

QQuickWindow *SelfTest::audienceWindow() const
{
    return m_ctx.audienceOutput->view();
}

void SelfTest::run()
{
    QDir().mkpath(m_options.outputDir);
    out() << "Autotest Lyne Studio (" << m_options.phase << ") — résultats dans " << m_options.outputDir << '\n' << Qt::flush;

    if (!m_ctx.library->isOpen()) {
        record(QStringLiteral("Bibliothèque locale ouverte"), false, { { QStringLiteral("error"), m_ctx.library->lastError() } });
        finish();
        return;
    }

    if (m_options.phase == QLatin1String("reopen")) {
        stepVerifyAfterRestart();
        finish();
        return;
    }
    if (m_options.phase == QLatin1String("reopen-closed")) {
        stepVerifyAfterClose();
        finish();
        return;
    }

    // L'autotest garde lui-même l'écran allumé du début à la fin : écran en veille, le système ne livre
    // aucune image vidéo. Cette demande porte un autre nom que celle de l'application, vérifiée plus loin.
    native::wakeDisplays(QStringLiteral("Lyne Studio : autotest"));
    m_selfTestAwake = native::inhibitDisplaySleep(QStringLiteral("Lyne Studio : autotest"));
    waitUntil([] { return !native::isMainDisplayAsleep(); }, 8000);

    stepEnvironment();
    if (m_options.phase == QLatin1String("interface")) {
        stepInterface();
        finish();
        return;
    }
    stepEmptyWindow();
    stepBuildService();

    if (!m_serviceBuilt && m_options.phase != QLatin1String("cloud")) {
        // Sans le service d'essai complet, la suite ne prouverait rien : on s'arrête ici, rapport écrit.
        skip(QStringLiteral("Suite du scénario"),
             QStringLiteral("le service d'essai n'a pas pu être construit en entier (voir l'essai précédent)"));
        finish();
        return;
    }

    if (m_options.phase == QLatin1String("prepare")) {
        stepPrepareForRestart();
        finish();
        return;
    }
    if (m_options.phase == QLatin1String("cloud")) {
        stepCloud();
        finish();
        return;
    }

    stepCloseAndReopenInProcess();
    stepScreenConfiguration();
    stepPreviewAndLive();
    stepEveryKindLive();
    stepAnnouncementsLayer();
    stepOutputResolutions();
    stepSequenceOnOutput();
    stepDisplayAwake();
    stepBlackAndSafety();
    stepStageDisplay();
    stepVideo();
    stepOutputFrame();
    stepEditorMatchesOutput();
    stepMediaOnOutput();
    stepAnimatedTitle();
    stepMeasuredLoad();
    stepMissingMedia();
    stepUnsupportedMedia();
    stepRehearsal();
    stepUndo();
    stepInspectorAndThemes();
    stepThemeLayout();
    stepPinnedBackground();
    stepTicker();
    stepBand();
    stepPip();
    stepCamera();
    stepPhone();
    stepShortcuts();
    stepShowPackage();
    stepControlServer();
    stepCloud();
    stepObs();
    stepHotplug();
    finish();
}

void SelfTest::finish()
{
    native::releaseDisplaySleep(m_selfTestAwake);
    m_selfTestAwake = 0;
    m_ctx.audienceOutput->close();
    m_ctx.stageOutput->close();
    pump(400);

    QJsonArray journal;
    if (auto *log = Journal::instance()) {
        for (const Journal::Entry &entry : log->entries()) {
            journal.append(QJsonObject {
                { QStringLiteral("time"), entry.time.toString(Qt::ISODateWithMs) },
                { QStringLiteral("level"), Journal::levelName(entry.level) },
                { QStringLiteral("category"), entry.category },
                { QStringLiteral("message"), entry.message },
            });
        }
    }

    const QJsonObject report {
        { QStringLiteral("generatedAt"), QDateTime::currentDateTime().toString(Qt::ISODate) },
        { QStringLiteral("phase"), m_options.phase },
        { QStringLiteral("version"), QCoreApplication::applicationVersion() },
        { QStringLiteral("total"), m_steps.size() },
        { QStringLiteral("failures"), m_failures },
        { QStringLiteral("steps"), m_steps },
        { QStringLiteral("skipped"), m_skipped },
        { QStringLiteral("journal"), journal },
    };

    const QString name = m_options.phase == QLatin1String("all") ? QStringLiteral("rapport.json")
                                                                  : QStringLiteral("rapport-%1.json").arg(m_options.phase);
    QFile file(QDir(m_options.outputDir).filePath(name));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(report).toJson(QJsonDocument::Indented));

    out() << '\n' << m_steps.size() << " essais, " << m_failures << " échec(s), " << m_skipped.size()
          << " non essayé(s). Rapport : " << file.fileName() << '\n' << Qt::flush;
    file.close();

    // Phase « prepare » : le programme s'arrête comme en cas de panne — sans fermer la base, sans rien
    // ranger. La phase « reopen » vérifie que le service et la dernière retouche ont survécu.
    if (m_options.phase == QLatin1String("prepare")) {
        out() << "ARRÊT BRUTAL : le programme est tué sans fermeture propre\n" << Qt::flush;
        std::fflush(nullptr);
#ifdef Q_OS_UNIX
        ::kill(::getpid(), SIGKILL);
#endif
        std::_Exit(m_failures == 0 ? 0 : 1);
    }
    QCoreApplication::exit(m_failures == 0 ? 0 : 1);
}

// --- Environnement --------------------------------------------------------------------

void SelfTest::stepEnvironment()
{
    QJsonArray screens;
    const auto infos = m_ctx.screens->screens();
    for (const ScreenInfo &info : infos) {
        screens.append(QJsonObject {
            { QStringLiteral("name"), info.name },
            { QStringLiteral("resolution"), info.resolutionText() },
            { QStringLiteral("geometry"), rectText(info.geometry) },
            { QStringLiteral("primary"), info.primary },
        });
    }
    record(QStringLiteral("Environnement, bibliothèque locale et écrans"), !infos.isEmpty(), {
        { QStringLiteral("system"), QSysInfo::prettyProductName() },
        { QStringLiteral("cpuArchitecture"), QSysInfo::currentCpuArchitecture() },
        { QStringLiteral("qtVersion"), QString::fromLatin1(qVersion()) },
        { QStringLiteral("schemaVersion"), m_ctx.library->database().schemaVersion() },
        { QStringLiteral("screens"), screens },
        { QStringLiteral("mediaCapabilities"), m_ctx.capabilities->toJson() },
        { QStringLiteral("mainDisplayAsleep"), native::isMainDisplayAsleep() },
    });
    if (native::isMainDisplayAsleep()) {
        // Constaté : écran en veille, le système ne livre aucune image vidéo, et les essais vidéo échouent à tort.
        out() << "[ATTENTION] L'écran principal est en veille : les essais qui décodent de la vidéo vont échouer. "
                 "Rallumez l'écran (les scripts d'essai le font avec « caffeinate »), puis relancez.\n" << Qt::flush;
    }
}

void SelfTest::stepEmptyWindow()
{
    pump(600);
    QJsonObject details;
    const QImage image = capture(m_ctx.mainWindow, QStringLiteral("00-regie-vide.png"), &details);
    record(QStringLiteral("Fenêtre de régie chargée, sans service"),
           !image.isNull() && brightest(image) > kContentThreshold && !m_ctx.live->isServiceOpen(), details);
    m_awakeAtRest = m_ctx.displayAwake->isActive() || m_ctx.displayAwake->isNeeded();
}

// --- Veille des écrans ---------------------------------------------------------------------------

void SelfTest::stepDisplayAwake()
{
    const QString name = QStringLiteral("Veille des écrans empêchée pendant le direct, permise au repos");
    if (!m_ctx.displayAwake->isSupported()) {
        skip(name, QStringLiteral("aucune implémentation sur cette plateforme ; l'application l'annonce à l'opérateur"));
        return;
    }
    // Ce que le système lui-même déclare : la demande de CE programme figure-t-elle parmi les demandes en cours ?
    const auto systemSeesIt = [] {
        QProcess pmset;
        pmset.start(QStringLiteral("/usr/bin/pmset"), { QStringLiteral("-g"), QStringLiteral("assertions") });
        if (!pmset.waitForFinished(5000))
            return false;
        const QString needle = QStringLiteral("pid %1(").arg(QCoreApplication::applicationPid());
        const QStringList lines = QString::fromUtf8(pmset.readAllStandardOutput()).split(QLatin1Char('\n'));
        for (const QString &line : lines) {
            if (line.contains(needle) && line.contains(QStringLiteral("PreventUserIdleDisplaySleep"))
                && line.contains(DisplayAwake::assertionName()))
                return true;
        }
        return false;
    };
    const bool onAir = m_ctx.live->isOnAir();
    const bool held = m_ctx.displayAwake->isActive();
    const bool seen = systemSeesIt();
    record(name, !m_awakeAtRest && onAir && held && seen, {
        { QStringLiteral("heldBeforeAnyOutput"), m_awakeAtRest },
        { QStringLiteral("onAir"), onAir },
        { QStringLiteral("held"), held },
        { QStringLiteral("seenBySystem"), seen },
        { QStringLiteral("statusText"), m_ctx.displayAwake->statusText() },
    });
}

// --- Critères 1 et 2 : créer un service et son déroulé ---------------------------------

void SelfTest::stepBuildService()
{
    QJsonObject details;
    bool ok = m_ctx.studio->newService(QStringLiteral("Culte d'essai — autotest"));

    // Traduction biblique d'exemple (texte fictif), au format documenté.
    const QVariantMap bible = m_ctx.studio->importBible(QUrl::fromLocalFile(sample(QStringLiteral("bible/exemple.lyne-bible.json"))));
    details.insert(QStringLiteral("bibleImport"), QJsonObject::fromVariantMap(bible));
    ok = ok && bible.value(QStringLiteral("ok")).toBool();
    const QString translationId = bible.value(QStringLiteral("translationId")).toString();

    // Chant importé depuis un fichier texte.
    const QVariantMap text = m_ctx.studio->readTextFile(QUrl::fromLocalFile(sample(QStringLiteral("chants/chant-exemple.txt"))));
    const QVariantMap song = m_ctx.studio->saveSong({}, text.value(QStringLiteral("text")).toString(), QStringLiteral("owned"));
    details.insert(QStringLiteral("songImport"), QJsonObject::fromVariantMap(song));
    ok = ok && song.value(QStringLiteral("ok")).toBool();
    m_songId = song.value(QStringLiteral("songId")).toString();

    // Médias : chacun passe un test de décodage ; la vidéo est copiée dans la bibliothèque.
    QString message;
    const bool imageOk = importMedia(sample(QStringLiteral("media/lyne-mire.png")), false, &m_imageId, &message);
    details.insert(QStringLiteral("imageImport"), message);
    const bool videoOk = importMedia(sample(QStringLiteral("media/lyne-mire-h264-aac.mp4")), true, &m_videoId, &message);
    details.insert(QStringLiteral("videoImport"), message);
    const MediaAsset video = m_ctx.library->mediaAsset(m_videoId);
    const bool videoCopied = video.managed && video.path.startsWith(m_ctx.library->mediaDirectory()) && video.exists();
    details.insert(QStringLiteral("videoCopiedIntoLibrary"), videoCopied);
    details.insert(QStringLiteral("videoCodec"), video.videoCodec);
    ok = ok && imageOk && videoOk && videoCopied;

    // Déroulé : chaque ajout se place après l'élément sélectionné.
    ok = ok && m_ctx.studio->addSection(QStringLiteral("Accueil")) == 0;
    ok = ok && m_ctx.studio->addCountdown(90, QStringLiteral("Le culte commence bientôt")) == 1;
    ok = ok && m_ctx.studio->addSection(QStringLiteral("Louange")) == 2;
    ok = ok && m_ctx.studio->addSong(m_songId) == 3;
    ok = ok && m_ctx.studio->addScripture(translationId, QStringLiteral("Jean 3:16-18")) == 4;
    ok = ok && m_ctx.studio->addMedia(m_imageId) == 5;
    ok = ok && m_ctx.studio->addMedia(m_videoId) == 6;
    ok = ok && m_ctx.studio->addAnnouncement(QStringLiteral("Repas partagé"), QStringLiteral("Dimanche prochain à midi\ndans la grande salle")) == 7;

    const Service &service = m_ctx.document->service();
    const QStringList expected { QStringLiteral("section"), QStringLiteral("countdown"), QStringLiteral("section"),
                                 QStringLiteral("song"), QStringLiteral("bible"), QStringLiteral("media"),
                                 QStringLiteral("media"), QStringLiteral("announcement") };
    ok = ok && kindsOf(service) == expected;
    details.insert(QStringLiteral("kinds"), QJsonArray::fromStringList(kindsOf(service)));
    details.insert(QStringLiteral("totalSlides"), service.totalSlides());
    ok = ok && service.items.value(3).slides.size() == 5 && service.items.value(4).slides.size() == 2;

    // Refus attendus : référence inconnue, passage absent de la traduction.
    const bool refusedUnknown = m_ctx.studio->addScripture(translationId, QStringLiteral("Livre inventé 3:1")) == -1;
    const bool refusedAbsent = m_ctx.studio->addScripture(translationId, QStringLiteral("Apocalypse 1:1")) == -1;
    details.insert(QStringLiteral("badReferencesRefused"), refusedUnknown && refusedAbsent);
    ok = ok && refusedUnknown && refusedAbsent && m_ctx.document->service().items.size() == 8;

    // Séquence de montage (image, texte et son superposés), après l'annonce : sa timeline et ses médias doivent
    // survivre à la fermeture et à la relance. Ses images restent immobiles, pour comparer l'antenne à l'identique.
    bool sequenceOk = false;
    {
        QString audioMessage;
        const bool audioOk = importMedia(sample(QStringLiteral("media/lyne-la-440.m4a")), true, &m_audioId, &audioMessage);
        details.insert(QStringLiteral("audioImport"), audioMessage);
        m_ctx.live->selectItem(7);
        const int sequence = m_ctx.studio->addSequence(QStringLiteral("Séquence d'essai"));
        const QVariantMap tracks = m_ctx.studio->sequenceOf(sequence);
        QHash<QString, QString> trackOf;
        for (const QVariant &track : tracks.value(QStringLiteral("tracks")).toList())
            trackOf.insert(track.toMap().value(QStringLiteral("kind")).toString(), track.toMap().value(QStringLiteral("id")).toString());
        const auto edit = [&](const QString &operation, const QVariantMap &arguments) {
            return m_ctx.studio->editSequence(sequence, operation, arguments).value(QStringLiteral("ok")).toBool();
        };
        sequenceOk = audioOk && sequence == 8
            && edit(QStringLiteral("addMedia"), { { "trackId", trackOf.value("image") }, { "mediaId", m_imageId }, { "start", 0 } })
            && edit(QStringLiteral("addText"), { { "trackId", trackOf.value("text") }, { "text", QStringLiteral("Séquence d'essai") }, { "start", 0 }, { "duration", 5000 } })
            && edit(QStringLiteral("addMedia"), { { "trackId", trackOf.value("audio") }, { "mediaId", m_audioId }, { "start", 0 } });
    }
    details.insert(QStringLiteral("sequenceBuilt"), sequenceOk);
    ok = ok && sequenceOk;

    // Présentation PowerPoint d'essai (contenu original), analysée puis importée modifiable, en dernier.
    bool presentationOk = false;
    if (m_ctx.presentations) {
        bool analyzed = false;
        bool analyzedOk = false;
        bool imported = false;
        bool importedOk = false;
        const auto onAnalyzed = connect(m_ctx.presentations, &PresentationImporter::analyzed, this, [&](bool success, const QString &) {
            analyzed = true;
            analyzedOk = success;
        });
        const auto onFinished = connect(m_ctx.presentations, &PresentationImporter::finished, this, [&](bool success, const QString &message, int) {
            imported = true;
            importedOk = success;
            details.insert(QStringLiteral("presentationImport"), message);
        });
        m_ctx.live->selectItem(8);
        m_ctx.presentations->analyze(QUrl::fromLocalFile(sample(QStringLiteral("presentations/lyne-exemple.pptx"))));
        waitUntil([&] { return analyzed; }, 20000);
        if (analyzedOk) {
            m_ctx.presentations->importEditable(QStringLiteral("owned"));
            waitUntil([&] { return imported; }, 30000);
        }
        disconnect(onAnalyzed);
        disconnect(onFinished);
        m_ctx.presentations->reset();
        presentationOk = analyzedOk && importedOk && m_ctx.document->service().items.size() == 10
            && m_ctx.document->service().items.at(9).kind == QLatin1String("presentation")
            && m_ctx.document->service().items.at(9).slides.size() == 4;
    }
    details.insert(QStringLiteral("presentationImported"), presentationOk);
    ok = ok && presentationOk;

    m_ctx.live->selectItem(3);
    showLibraryTab(2);   // Chants
    capture(m_ctx.mainWindow, QStringLiteral("01-regie-service.png"), &details);

    record(QStringLiteral("Service créé avec chant, passage biblique importé, image, vidéo, annonce, séquence de montage, présentation PowerPoint et compte à rebours"), ok, details);
    m_serviceBuilt = ok;
}

void SelfTest::stepCloseAndReopenInProcess()
{
    const QString id = m_ctx.document->service().id;
    const QJsonObject before = m_ctx.document->service().toJson();

    m_ctx.document->close();
    const bool closed = !m_ctx.live->isServiceOpen() && m_ctx.live->rundown()->count() == 0;
    const bool reopened = m_ctx.studio->openService(id);
    const QJsonObject after = m_ctx.document->service().toJson();

    record(QStringLiteral("Service fermé puis rouvert : ordre et contenus identiques"), closed && reopened && before == after, {
        { QStringLiteral("closed"), closed },
        { QStringLiteral("reopened"), reopened },
        { QStringLiteral("identical"), before == after },
        { QStringLiteral("items"), int(m_ctx.document->service().items.size()) },
    });
}

// --- Critère 4 : écrans et sorties -------------------------------------------------------

void SelfTest::stepScreenConfiguration()
{
    QJsonObject details;
    QString audienceId = screenIdMatching(m_options.screenFilter);
    if (audienceId.isEmpty())
        audienceId = m_ctx.screens->primaryId();
    const QString stageId = screenIdMatching(m_options.stageScreenFilter);

    m_ctx.screenConfig->setRole(audienceId, QStringLiteral("audience"));
    if (!stageId.isEmpty())
        m_ctx.screenConfig->setRole(stageId, QStringLiteral("stage"));
    const bool dirtyBefore = m_ctx.screenConfig->isDirty();
    bool ok = m_ctx.screenConfig->apply();
    ok = ok && waitUntil([this] { return audienceWindow() && audienceWindow()->isExposed(); }, 5000);
    if (!stageId.isEmpty())
        ok = ok && waitUntil([this] { return m_ctx.stageOutput->view() && m_ctx.stageOutput->view()->isExposed(); }, 5000);
    pump(900);

    QScreen *screen = m_ctx.screens->screenById(audienceId);
    if (ok && audienceWindow() && screen) {
        details.insert(QStringLiteral("audienceScreen"), screen->name());
        details.insert(QStringLiteral("audienceMode"), m_ctx.audienceOutput->modeKey());
        details.insert(QStringLiteral("audienceWindow"), rectText(audienceWindow()->geometry()));
        details.insert(QStringLiteral("screenGeometry"), rectText(screen->geometry()));
        details.insert(QStringLiteral("nativeWindowLevel"), int(native::windowLevel(audienceWindow())));
        if (m_ctx.audienceOutput->modeKey() == QLatin1String("borderless"))
            ok = ok && audienceWindow()->screen() == screen && audienceWindow()->geometry().contains(screen->geometry());
    }
    details.insert(QStringLiteral("stageActive"), m_ctx.stageOutput->isActive());
    details.insert(QStringLiteral("summary"), m_ctx.screenConfig->summary());
    // L'état d'antenne ne dit « la salle voit » qu'après la confirmation du moteur (image présentée, placement contrôlé).
    const bool confirmed = waitUntil([this] { return m_ctx.audienceOutput->isShowing(); }, 5000) && m_ctx.air->room() == QLatin1String("showing");
    details.insert(QStringLiteral("roomConfirmedByEngine"), confirmed);
    details.insert(QStringLiteral("roomText"), m_ctx.air->roomText());
    ok = ok && confirmed;

    // Annuler : un changement préparé puis abandonné ne touche pas à la sortie.
    m_ctx.screenConfig->setRole(audienceId, QStringLiteral("none"));
    const bool pending = m_ctx.screenConfig->isDirty();
    m_ctx.screenConfig->cancel();
    const bool cancelled = pending && !m_ctx.screenConfig->isDirty() && m_ctx.audienceOutput->isActive();
    details.insert(QStringLiteral("cancelKeepsOutput"), cancelled);

    // Restaurer la configuration précédente : on ferme tout, puis on revient en arrière.
    m_ctx.screenConfig->setRole(audienceId, QStringLiteral("none"));
    if (!stageId.isEmpty())
        m_ctx.screenConfig->setRole(stageId, QStringLiteral("none"));
    m_ctx.screenConfig->apply();
    pump(500);
    const bool closedAll = !m_ctx.audienceOutput->isActive() && !m_ctx.stageOutput->isActive()
        && m_ctx.air->room() == QLatin1String("closed") && m_ctx.air->roomText().contains(QStringLiteral("sortie fermée"));
    const bool restored = m_ctx.screenConfig->hasPrevious() && m_ctx.screenConfig->restorePrevious()
        && waitUntil([this] { return audienceWindow() && audienceWindow()->isExposed(); }, 5000);
    pump(900);
    details.insert(QStringLiteral("closedThenRestored"), closedAll && restored);

    // La configuration est enregistrée pour le prochain démarrage.
    const bool saved = !m_ctx.library->settingObject(QStringLiteral("screens.config")).isEmpty();
    details.insert(QStringLiteral("savedForNextStart"), saved);

    record(QStringLiteral("Configuration des écrans : appliquer, annuler, restaurer la précédente"),
           dirtyBefore && ok && cancelled && closedAll && restored && saved, details);
}

// --- Critère 3 : prévisualiser, envoyer, suivant, retour -----------------------------------

void SelfTest::stepPreviewAndLive()
{
    QJsonObject details;
    const int song = itemIndexOfKind(QStringLiteral("song"));

    // Prévisualiser : sélectionner un élément n'envoie rien à l'antenne.
    m_ctx.live->selectItem(song);
    m_ctx.live->selectSlide(song, 1);
    pump(300);
    const bool previewOnly = !m_ctx.live->isOnAir() && m_ctx.live->slides()->count() == 5;
    // Sortie ouverte, rien d'envoyé : « EN ATTENTE », pas « EN DIRECT ».
    waitUntil([this] { return m_ctx.audienceOutput->isShowing(); }, 5000);
    const QQuickItem *monitor = uiItem(QStringLiteral("liveMonitor"));
    const bool waiting = m_ctx.air->program() == QLatin1String("none") && monitor
        && monitor->property("zone").toString() == QStringLiteral("EN ATTENTE");
    const QImage empty = capture(audienceWindow(), QStringLiteral("02-sortie-avant-direct.png"), &details);
    const bool outputStillEmpty = !empty.isNull() && brightest(empty) <= kBlackThreshold;
    QJsonObject desk;
    capture(m_ctx.mainWindow, QStringLiteral("03-regie-previsualisation.png"), &desk);

    // Envoyer en direct la diapositive sélectionnée.
    const bool sent = m_ctx.live->sendSelectionLive() && m_ctx.live->liveItem() == song && m_ctx.live->liveSlide() == 1;
    pump(350);
    const QImage first = capture(audienceWindow(), QStringLiteral("04-sortie-en-direct.png"), &details);
    const bool shown = !first.isNull() && brightest(first) > kContentThreshold;
    // La sortie affiche réellement : cette fois, et cette fois seulement, tout dit « EN DIRECT ».
    const bool liveEverywhere = m_ctx.air->isLive() && monitor && monitor->property("zone").toString() == QStringLiteral("EN DIRECT")
        && Journal::instance() && Journal::instance()->lastMessage().startsWith(QStringLiteral("En direct : "));
    details.insert(QStringLiteral("waitingBeforeSend"), waiting);
    details.insert(QStringLiteral("liveBecauseOutputShows"), liveEverywhere);
    details.insert(QStringLiteral("journal"), Journal::instance() ? Journal::instance()->lastMessage() : QString());

    // Suivant, puis retour : la sortie change, puis revient exactement.
    const bool advanced = m_ctx.live->next() && m_ctx.live->liveSlide() == 2;
    pump(350);
    QJsonObject nextDetails;
    const QImage second = capture(audienceWindow(), QStringLiteral("05-sortie-suivante.png"), &nextDetails);
    const bool returned = m_ctx.live->previous() && m_ctx.live->liveSlide() == 1;
    pump(350);
    QJsonObject backDetails;
    const QImage third = capture(audienceWindow(), {}, &backDetails);
    capture(m_ctx.mainWindow, QStringLiteral("06-regie-en-direct.png"), &desk);

    details.insert(QStringLiteral("previewDidNotGoLive"), previewOnly && outputStillEmpty);
    details.insert(QStringLiteral("sent"), sent);
    details.insert(QStringLiteral("differenceAfterNext"), difference(first, second));
    details.insert(QStringLiteral("differenceAfterReturn"), difference(first, third));
    details.insert(QStringLiteral("serviceStatus"), m_ctx.live->serviceStatus());

    record(QStringLiteral("Prévisualiser, envoyer en direct, diapositive suivante, retour en arrière"),
           previewOnly && outputStillEmpty && waiting && sent && shown && liveEverywhere && advanced && returned
               && difference(first, second) > kDifferentImage && difference(first, third) < kSameImage
               && m_ctx.live->serviceStatus() == QLatin1String("live"),
           details);
}

// --- Stabilisation : chaque sorte d'élément se prévisualise, passe à l'antenne, et l'on revient en arrière ----------

void SelfTest::stepEveryKindLive()
{
    QJsonObject details;
    const bool showing = waitUntil([this] { return m_ctx.audienceOutput->isShowing(); }, 5000);
    QList<int> order;
    for (int i = 0; i < m_ctx.document->service().items.size(); ++i) {
        if (m_ctx.document->service().items.at(i).kind != QLatin1String("section"))
            order << i;
    }
    bool ok = showing && order.size() == 8;
    QJsonArray rows;
    QImage previous;
    QString previousKind;
    QHash<int, QImage> shownOf;
    for (const int index : std::as_const(order)) {
        const ServiceItem item = m_ctx.document->service().items.at(index);
        // Prévisualiser : sélectionner ne change ni le programme ni la sortie.
        const int liveBefore = m_ctx.live->liveItem();
        const QString kindBefore = liveBefore >= 0 ? m_ctx.document->service().items.at(liveBefore).kind : QString();
        QJsonObject scratch;
        const QImage before = capture(audienceWindow(), {}, &scratch);
        m_ctx.live->selectItem(index);
        pump(250);
        const QImage during = capture(audienceWindow(), {}, &scratch);
        // Une vidéo ou un compte à rebours au programme bouge d'eux-mêmes : on ne compare alors que la position.
        const bool moving = kindBefore == QLatin1String("countdown") || kindBefore == QLatin1String("media");
        const bool previewOnly = m_ctx.live->liveItem() == liveBefore && m_ctx.live->selectedItem() == index
            && !m_ctx.live->resolvedSlide(index, 0).isEmpty() && (moving || difference(before, during) < kSameImage);
        // À l'antenne : la sortie montre réellement l'élément.
        const bool sent = m_ctx.live->goToItem(index) && m_ctx.live->liveItem() == index && m_ctx.live->liveSlide() == 0;
        pump(item.kind == QLatin1String("media") || item.kind == QLatin1String("presentation") ? 1200 : 500);
        const QImage shown = capture(audienceWindow(), QStringLiteral("p5-%1-%2.png").arg(index).arg(item.kind), &scratch);
        const bool visible = !shown.isNull() && brightest(shown) > kContentThreshold;
        const double change = previous.isNull() ? 255.0 : difference(previous, shown);
        // Deux mires à la suite (image puis vidéo de la même mire) peuvent se ressembler : seul compte qu'elles s'affichent.
        const bool changed = (previousKind == QLatin1String("media") && item.kind == QLatin1String("media")) || change > kDifferentImage;
        rows.append(QJsonObject {
            { QStringLiteral("index"), index }, { QStringLiteral("kind"), item.kind }, { QStringLiteral("title"), item.title },
            { QStringLiteral("previewOnly"), previewOnly }, { QStringLiteral("sent"), sent }, { QStringLiteral("visible"), visible },
            { QStringLiteral("brightest"), brightest(shown) }, { QStringLiteral("differenceFromPrevious"), change },
            { QStringLiteral("airState"), m_ctx.air->program() },
        });
        ok = ok && previewOnly && sent && visible && changed && m_ctx.air->isLive();
        previous = shown;
        previousKind = item.kind;
        shownOf.insert(index, shown);
    }
    details.insert(QStringLiteral("items"), rows);

    // Revenir en arrière : depuis la présentation, « Précédent » rend l'annonce telle qu'elle était à l'antenne.
    const int last = order.value(order.size() - 1);
    const int beforeLast = order.value(order.size() - 2);
    const bool back = m_ctx.live->previous() && m_ctx.live->liveItem() == beforeLast;
    pump(500);
    QJsonObject scratch;
    const QImage returned = capture(audienceWindow(), QStringLiteral("p5-retour.png"), &scratch);
    const double sameAsBefore = difference(returned, shownOf.value(beforeLast));
    details.insert(QStringLiteral("backFrom"), m_ctx.document->service().items.value(last).kind);
    details.insert(QStringLiteral("backTo"), m_ctx.document->service().items.value(beforeLast).kind);
    details.insert(QStringLiteral("differenceAfterReturn"), sameAsBefore);
    ok = ok && back && sameAsBefore < kDifferentImage;

    record(QStringLiteral("Chaque sorte d'élément (compte à rebours, chant, passage, image, vidéo, annonce, séquence, présentation) prévisualisée sans "
                          "toucher l'antenne, mise en direct et vue sur la sortie, puis retour en arrière"), ok, details);
}

// --- Stabilisation : le calque des annonces passe par-dessus le programme et le rend intact ------------------------

void SelfTest::stepAnnouncementsLayer()
{
    QJsonObject details;
    const int song = itemIndexOfKind(QStringLiteral("song"));
    bool ok = m_ctx.live->goTo(song, 1);
    pump(500);
    const QImage program = capture(audienceWindow(), {}, &details);
    const QString programTitle = m_ctx.air->inputs().programTitle;

    const bool started = m_ctx.live->startAnnouncements() && m_ctx.live->isAnnouncementsOn();
    pump(500);
    const QImage over = capture(audienceWindow(), QStringLiteral("p5-annonces.png"), &details);
    const bool covers = difference(program, over) > kDifferentImage && brightest(over) > kContentThreshold;
    const bool programKept = m_ctx.live->liveItem() == song && m_ctx.live->liveSlide() == 1;
    const bool airSaysIt = m_ctx.air->isLive() && m_ctx.air->inputs().programTitle.startsWith(QStringLiteral("Annonces"));
    details.insert(QStringLiteral("airTitleDuringAnnouncements"), m_ctx.air->inputs().programTitle);

    // Noir reste au-dessus des annonces.
    m_ctx.live->setBlack(true);
    pump(300);
    const bool blackOver = brightest(capture(audienceWindow(), {}, &details)) <= kBlackThreshold;
    m_ctx.live->setBlack(false);

    // Effacer les annonces rend le programme tel qu'il était.
    m_ctx.live->clearAnnouncements();
    pump(500);
    const QImage after = capture(audienceWindow(), {}, &details);
    const double restored = difference(program, after);
    const bool titleBack = m_ctx.air->inputs().programTitle == programTitle;
    // « Effacer tout » les retire aussi.
    const bool clearedByAll = m_ctx.live->startAnnouncements() && (m_ctx.live->clearAll(), !m_ctx.live->isAnnouncementsOn());
    m_ctx.live->setTextCleared(false);
    m_ctx.live->setMediaCleared(false);

    details.insert(QStringLiteral("started"), started);
    details.insert(QStringLiteral("coversProgram"), covers);
    details.insert(QStringLiteral("programUnchanged"), programKept);
    details.insert(QStringLiteral("blackAboveAnnouncements"), blackOver);
    details.insert(QStringLiteral("differenceAfterClear"), restored);
    ok = ok && started && covers && programKept && airSaysIt && blackOver && restored < kSameImage * 2 && titleBack && clearedByAll;
    record(QStringLiteral("Calque des annonces : par-dessus le programme sans le changer, sous le noir, effacé pour rendre le programme intact"),
           ok, details);
}

// --- Stabilisation : même composition sur une sortie en 1920 × 1080 et en 1280 × 720 ------------------------------

void SelfTest::stepOutputResolutions()
{
    QJsonObject details;
    const QString audienceId = screenIdMatching(m_options.screenFilter);
    const QString stageId = screenIdMatching(m_options.stageScreenFilter);
    if (audienceId.isEmpty() || stageId.isEmpty()) {
        skip(QStringLiteral("Sortie de l'Assemblée à deux résolutions"), QStringLiteral("il faut deux écrans (virtuels) de résolutions différentes"));
        return;
    }
    const int bible = itemIndexOfKind(QStringLiteral("bible"));
    bool ok = m_ctx.live->goTo(bible, 0);
    pump(500);
    const QImage large = capture(audienceWindow(), QStringLiteral("p5-sortie-ecran-1.png"), &details);
    const QSize largeSize = audienceWindow() ? audienceWindow()->size() * audienceWindow()->devicePixelRatio() : QSize();

    // L'Assemblée passe sur l'autre écran, de résolution différente, par la configuration des écrans.
    m_ctx.screenConfig->setRole(audienceId, QStringLiteral("none"));
    m_ctx.screenConfig->setRole(stageId, QStringLiteral("audience"));
    ok = ok && m_ctx.screenConfig->apply();
    ok = ok && waitUntil([this, stageId] { return m_ctx.audienceOutput->isShowing() && m_ctx.audienceOutput->targetScreenId() == stageId; }, 8000);
    pump(900);
    const QImage small = capture(audienceWindow(), QStringLiteral("p5-sortie-ecran-2.png"), &details);
    const QSize smallSize = audienceWindow() ? audienceWindow()->size() * audienceWindow()->devicePixelRatio() : QSize();
    const double gap = difference(large, small);

    // Retour à la configuration d'avant.
    const bool restored = m_ctx.screenConfig->restorePrevious()
        && waitUntil([this, audienceId] { return m_ctx.audienceOutput->isShowing() && m_ctx.audienceOutput->targetScreenId() == audienceId; }, 8000);
    pump(900);

    details.insert(QStringLiteral("firstOutput"), QStringLiteral("%1 x %2").arg(largeSize.width()).arg(largeSize.height()));
    details.insert(QStringLiteral("secondOutput"), QStringLiteral("%1 x %2").arg(smallSize.width()).arg(smallSize.height()));
    details.insert(QStringLiteral("difference"), gap);
    details.insert(QStringLiteral("restored"), restored);
    ok = ok && largeSize != smallSize && !large.isNull() && !small.isNull() && brightest(small) > kContentThreshold
        && gap < kDifferentImage && restored;
    record(QStringLiteral("Sortie de l'Assemblée à deux résolutions (%1 et %2) : même composition, texte entier, configuration rétablie")
               .arg(details.value(QStringLiteral("firstOutput")).toString(), details.value(QStringLiteral("secondOutput")).toString()),
           ok, details);
}

// --- Timeline multipiste : une séquence superposée sur la vraie sortie, instant par instant -------------------------

void SelfTest::stepSequenceOnOutput()
{
    QJsonObject details;
    SequencePlayer *player = m_ctx.programSequence;
    if (!player || m_audioId.isEmpty()) {
        skip(QStringLiteral("Séquence de montage sur la sortie"), QStringLiteral("lecteur de séquence ou son d'essai absent"));
        return;
    }
    // Une séquence d'essai, au bout du déroulé : vidéo plein cadre 0–4,5 s ; image en haut à droite 1–3 s ; texte en
    // bas à gauche 2–4,5 s, qui apparaît par images clés d'opacité (0 → 1 en une seconde) ; titre en haut à gauche
    // 3,2–4,5 s, sans fondu ; son 0–3 s.
    m_ctx.live->selectItem(int(m_ctx.document->service().items.size()) - 1);
    const int index = m_ctx.studio->addSequence(QStringLiteral("Séquence superposée"));
    QHash<QString, QString> trackOf;
    for (const QVariant &track : m_ctx.studio->sequenceOf(index).value(QStringLiteral("tracks")).toList())
        trackOf.insert(track.toMap().value(QStringLiteral("kind")).toString(), track.toMap().value(QStringLiteral("id")).toString());
    QStringList failedEdits;
    const auto edit = [&](const QString &operation, const QVariantMap &arguments) {
        const QVariantMap result = m_ctx.studio->editSequence(index, operation, arguments);
        if (!result.value(QStringLiteral("ok")).toBool())
            failedEdits << operation + QStringLiteral(" : ") + result.value(QStringLiteral("message")).toString();
        return result.value(QStringLiteral("id")).toString();
    };
    const auto set = [&](const QString &clip, const QString &field, const QVariant &value) {
        edit(QStringLiteral("setClip"), { { QStringLiteral("clipId"), clip }, { QStringLiteral("field"), field }, { QStringLiteral("value"), value } });
    };
    const QString video = edit(QStringLiteral("addMedia"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("video")) },
                                                             { QStringLiteral("mediaId"), m_videoId }, { QStringLiteral("start"), 0 } });
    set(video, QStringLiteral("loop"), true);
    edit(QStringLiteral("trimClip"), { { QStringLiteral("clipId"), video }, { QStringLiteral("edge"), QStringLiteral("end") }, { QStringLiteral("time"), 4500 } });
    const QString image = edit(QStringLiteral("addMedia"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("image")) },
                                                             { QStringLiteral("mediaId"), m_imageId }, { QStringLiteral("start"), 1000 } });
    edit(QStringLiteral("trimClip"), { { QStringLiteral("clipId"), image }, { QStringLiteral("edge"), QStringLiteral("end") }, { QStringLiteral("time"), 3000 } });
    set(image, QStringLiteral("x"), 0.55);
    set(image, QStringLiteral("y"), 0.05);
    set(image, QStringLiteral("w"), 0.40);
    set(image, QStringLiteral("h"), 0.40);
    set(image, QStringLiteral("fit"), QStringLiteral("stretch"));
    const QString text = edit(QStringLiteral("addText"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("text")) },
                                                           { QStringLiteral("text"), QStringLiteral("LYNE") }, { QStringLiteral("start"), 2000 },
                                                           { QStringLiteral("duration"), 2500 } });
    set(text, QStringLiteral("x"), 0.05);
    set(text, QStringLiteral("y"), 0.58);
    set(text, QStringLiteral("w"), 0.45);
    set(text, QStringLiteral("h"), 0.36);
    set(text, QStringLiteral("style.size"), 200);
    set(text, QStringLiteral("style.weight"), 900);
    edit(QStringLiteral("setKeyframe"), { { QStringLiteral("clipId"), text }, { QStringLiteral("property"), QStringLiteral("opacity") },
                                          { QStringLiteral("t"), 0 }, { QStringLiteral("value"), 0.0 } });
    edit(QStringLiteral("setKeyframe"), { { QStringLiteral("clipId"), text }, { QStringLiteral("property"), QStringLiteral("opacity") },
                                          { QStringLiteral("t"), 1000 }, { QStringLiteral("value"), 1.0 } });
    const QString title = edit(QStringLiteral("addText"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("title")) },
                                                            { QStringLiteral("text"), QStringLiteral("TITRE") }, { QStringLiteral("start"), 3200 },
                                                            { QStringLiteral("duration"), 1300 } });
    set(title, QStringLiteral("x"), 0.04);
    set(title, QStringLiteral("y"), 0.04);
    set(title, QStringLiteral("w"), 0.40);
    set(title, QStringLiteral("h"), 0.16);
    set(title, QStringLiteral("style.bandColor"), QStringLiteral("#ffffffff"));
    set(title, QStringLiteral("style.color"), QStringLiteral("#000000"));
    const QString sound = edit(QStringLiteral("addMedia"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("audio")) },
                                                             { QStringLiteral("mediaId"), m_audioId }, { QStringLiteral("start"), 0 } });
    edit(QStringLiteral("trimClip"), { { QStringLiteral("clipId"), sound }, { QStringLiteral("edge"), QStringLiteral("end") }, { QStringLiteral("time"), 3000 } });
    details.insert(QStringLiteral("failedEdits"), QJsonArray::fromStringList(failedEdits));

    // Zones de l'image : en fractions de la sortie.
    const auto region = [](const QImage &image, double x, double y, double w, double h) {
        return image.copy(QRect(int(x * image.width()), int(y * image.height()), int(w * image.width()), int(h * image.height())));
    };
    const auto luma = [](const QImage &image) {
        const QImage small = image.scaled(160, 90).convertToFormat(QImage::Format_RGB32);
        double sum = 0;
        for (int y = 0; y < small.height(); ++y) {
            for (int x = 0; x < small.width(); ++x) {
                const QRgb p = small.pixel(x, y);
                sum += 0.2126 * qRed(p) + 0.7152 * qGreen(p) + 0.0722 * qBlue(p);
            }
        }
        return sum / (small.width() * small.height());
    };
    const auto whiteShare = [](const QImage &image) {
        const QImage small = image.scaled(160, 90).convertToFormat(QImage::Format_RGB32);
        int white = 0;
        for (int y = 0; y < small.height(); ++y) {
            for (int x = 0; x < small.width(); ++x) {
                const QRgb p = small.pixel(x, y);
                white += qRed(p) > 235 && qGreen(p) > 235 && qBlue(p) > 235 ? 1 : 0;
            }
        }
        return double(white) / (small.width() * small.height());
    };
    // Capture de la sortie à l'instant voulu de la séquence (l'instant réellement atteint est noté).
    QJsonArray instants;
    const auto at = [&](qint64 target, const QString &name) {
        waitUntil([&] { return player->position() >= target || !player->isPlaying(); }, 8000);
        QJsonObject scratch;
        const QImage frame = capture(audienceWindow(), name.isEmpty() ? QString() : name + QStringLiteral(".png"), &scratch);
        instants.append(QJsonObject { { QStringLiteral("target"), target }, { QStringLiteral("reached"), player->position() } });
        return frame;
    };

    // Délai d'apparition du titre (prévu à 3,2 s), mesuré de bout en bout : l'instant où le lecteur le publie, puis
    // la première image affichée par la sortie dont la scène le contient (synchronisation du rendu, puis échange).
    QElapsedTimer wall;
    wall.start();
    qint64 titlePublishedAt = -1;      // position du lecteur
    qint64 titlePublishedWall = -1;
    std::atomic<qint64> titleSyncedWall { -1 };
    std::atomic<qint64> titleShownWall { -1 };
    std::atomic<bool> titleArmed { false };
    const auto watchTitle = [&] {
        if (titlePublishedAt >= 0)
            return;
        for (const QVariant &row : player->layers()->rows()) {
            const QVariantMap layer = row.toMap();
            if (layer.value(QStringLiteral("clipId")).toString() == title && layer.value(QStringLiteral("visible")).toBool()) {
                titlePublishedAt = player->position();
                titlePublishedWall = wall.elapsed();
                titleArmed = true;     // la prochaine synchronisation du rendu emporte la scène avec le titre
                return;
            }
        }
    };
    const QMetaObject::Connection titleRows = connect(player->layers(), &QAbstractItemModel::rowsInserted, this, watchTitle);
    const QMetaObject::Connection titleReset = connect(player->layers(), &QAbstractItemModel::modelReset, this, watchTitle);
    const QMetaObject::Connection titleData = connect(player->layers(), &QAbstractItemModel::dataChanged, this, watchTitle);
    QQuickWindow *output = audienceWindow();
    const QMetaObject::Connection titleSync = output ? connect(output, &QQuickWindow::afterSynchronizing, this, [&] {
        if (titleArmed && titleSyncedWall < 0)
            titleSyncedWall = wall.elapsed();
    }, Qt::DirectConnection) : QMetaObject::Connection();
    const QMetaObject::Connection titleSwap = output ? connect(output, &QQuickWindow::frameSwapped, this, [&] {
        if (titleSyncedWall >= 0 && titleShownWall < 0)
            titleShownWall = wall.elapsed();
    }, Qt::DirectConnection) : QMetaObject::Connection();

    // Envoyée en direct : la séquence part du début, tout se superpose selon le curseur.
    bool ok = failedEdits.isEmpty() && m_ctx.live->goToItem(index) && player->isLoaded() && player->isPlaying();
    const QImage t500 = at(500, QStringLiteral("p1-sequence-0500"));
    const QImage t1600 = at(1600, QStringLiteral("p1-sequence-1600"));
    const QImage t2200 = at(2200, {});
    const QImage t2600 = at(2600, {});
    const QImage t2950 = at(2950, QStringLiteral("p1-sequence-2950"));
    const QImage t3100 = at(3100, {});
    const QImage t3350 = at(3350, QStringLiteral("p1-sequence-3350"));
    disconnect(titleRows);
    disconnect(titleReset);
    disconnect(titleData);
    disconnect(titleSync);
    disconnect(titleSwap);
    // Le rendu est fini avec ces compteurs : on peut les lire sans course.
    waitUntil([&] { return titleShownWall >= 0; }, 1000);
    const qint64 titleScheduleLateMs = titlePublishedAt >= 0 ? titlePublishedAt - 3200 : -1;
    const qint64 titleRenderMs = titleShownWall >= 0 && titlePublishedWall >= 0 ? titleShownWall - titlePublishedWall : -1;
    details.insert(QStringLiteral("titleAppearance"), QJsonObject {
        { QStringLiteral("scheduledMs"), 3200 },
        { QStringLiteral("publishedAtMs"), titlePublishedAt },
        { QStringLiteral("publishLateMs"), titleScheduleLateMs },
        { QStringLiteral("publishToShownMs"), titleRenderMs },
        { QStringLiteral("totalLateMs"), titleScheduleLateMs >= 0 && titleRenderMs >= 0 ? titleScheduleLateMs + titleRenderMs : -1 } });
    // Le titre paraît au plus 3 images (60 Hz) après son instant, plus une image de publication.
    const bool titlePrompt = titleScheduleLateMs >= 0 && titleScheduleLateMs <= 34 && titleRenderMs >= 0 && titleRenderMs <= 50;
    details.insert(QStringLiteral("titlePrompt"), titlePrompt);
    const QVariantMap stats = player->stats();
    details.insert(QStringLiteral("instants"), instants);
    details.insert(QStringLiteral("sync"), QJsonObject::fromVariantMap(stats));

    // L'image arrive à 1 s, par-dessus la vidéo : sa zone change, puis reste fixe alors que la vidéo bouge dessous.
    const double imageArrives = difference(region(t500, 0.55, 0.05, 0.40, 0.40), region(t1600, 0.55, 0.05, 0.40, 0.40));
    const double imageStill = difference(region(t1600, 0.55, 0.05, 0.40, 0.40), region(t2600, 0.55, 0.05, 0.40, 0.40));
    const double imageLeaves = difference(region(t2950, 0.55, 0.05, 0.40, 0.40), region(t3100, 0.55, 0.05, 0.40, 0.40));
    // Le texte s'allume par ses images clés (opacité 0 → 1 de 2 à 3 s) : sa zone s'éclaire à chaque instant mesuré.
    const double textBefore = luma(region(t1600, 0.05, 0.58, 0.45, 0.36));
    const double textLow = luma(region(t2200, 0.05, 0.58, 0.45, 0.36));
    const double textHalf = luma(region(t2600, 0.05, 0.58, 0.45, 0.36));
    const double textFull = luma(region(t3100, 0.05, 0.58, 0.45, 0.36));
    // Le titre, sans fondu, arrive à 3,2 s : absent à 3,1 s, là à 3,35 s.
    const double titleBefore = whiteShare(region(t3100, 0.04, 0.04, 0.40, 0.16));
    const double titleAfter = whiteShare(region(t3350, 0.04, 0.04, 0.40, 0.16));
    details.insert(QStringLiteral("imageArrives"), imageArrives);
    details.insert(QStringLiteral("imageStillOverMovingVideo"), imageStill);
    details.insert(QStringLiteral("imageLeavesAt3s"), imageLeaves);
    details.insert(QStringLiteral("textLuma"), QJsonArray { textBefore, textLow, textHalf, textFull });
    details.insert(QStringLiteral("titleWhiteShare"), QJsonArray { titleBefore, titleAfter });
    const bool layered = imageArrives > kDifferentImage && imageStill < kSameImage * 2 && imageLeaves > kDifferentImage;
    // À 2,6 s l'opacité vaut 0,6 : la zone a gagné environ 60 % de ce qu'elle gagne à pleine opacité.
    const double gainFull = textFull - textBefore;
    const double share = gainFull > 0 ? (textHalf - textBefore) / gainFull : 0;
    details.insert(QStringLiteral("textOpacityAt2600"), share);
    const bool keyframed = gainFull > 4.0 && share > 0.35 && share < 0.85 && textLow >= textBefore - 1.0;
    const bool onTime = titleBefore < 0.05 && titleAfter > 0.5 && titlePrompt;
    const bool synced = stats.value(QStringLiteral("maxDriftMs")).toLongLong() <= SequencePlayer::kResyncMs + 60
        && stats.value(QStringLiteral("samples")).toInt() > 10;
    details.insert(QStringLiteral("layered"), layered);
    details.insert(QStringLiteral("keyframed"), keyframed);
    details.insert(QStringLiteral("onTime"), onTime);
    details.insert(QStringLiteral("synced"), synced);

    // Noir passe par-dessus sans arrêter la lecture ; retiré, la séquence est toujours là, plus loin.
    m_ctx.live->setBlack(true);
    pump(250);
    const qint64 beforeBlack = player->position();
    const bool blackShown = brightest(capture(audienceWindow(), {}, &details)) <= kBlackThreshold;
    pump(300);
    const bool keptPlaying = player->isPlaying() && player->position() > beforeBlack;
    m_ctx.live->setBlack(false);
    details.insert(QStringLiteral("blackWithoutStopping"), blackShown && keptPlaying);

    // Recherche, pause, arrêt, depuis la régie.
    player->seek(1600);
    pump(400);
    const QImage sought = capture(audienceWindow(), {}, &details);
    const bool seekShowsImage = difference(region(sought, 0.55, 0.05, 0.40, 0.40), region(t1600, 0.55, 0.05, 0.40, 0.40)) < kSameImage * 2;
    player->pause();
    const qint64 paused = player->position();
    pump(400);
    const bool pauseHolds = !player->isPlaying() && player->position() == paused;
    player->stop();
    const bool stopped = player->position() == 0 && !player->isPlaying();
    details.insert(QStringLiteral("seekPauseStop"), seekShowsImage && pauseHolds && stopped);

    // Contrôles de piste, réglés hors antenne puis appliqués : la piste Images masquée n'est plus vue.
    edit(QStringLiteral("setTrack"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("image")) }, { QStringLiteral("flag"), QStringLiteral("visible") },
                                       { QStringLiteral("on"), false } });
    const bool pendingFirst = m_ctx.live->isProgramPending();
    player->seek(1600);
    pump(300);
    const QImage stillVisible = capture(audienceWindow(), {}, &details);
    const bool waitsForOperator = pendingFirst
        && difference(region(stillVisible, 0.55, 0.05, 0.40, 0.40), region(t1600, 0.55, 0.05, 0.40, 0.40)) < kSameImage * 2;
    const bool applied = m_ctx.live->applyProgramEdits() && player->isLoaded();
    player->seek(1600);
    pump(400);
    const QImage hidden = capture(audienceWindow(), QStringLiteral("p1-piste-masquee.png"), &details);
    const bool trackHidden = difference(region(hidden, 0.55, 0.05, 0.40, 0.40), region(t1600, 0.55, 0.05, 0.40, 0.40)) > kDifferentImage;
    // Son muet : le lecteur du son est coupé ; solo sur les titres : la vidéo disparaît.
    edit(QStringLiteral("setTrack"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("audio")) }, { QStringLiteral("flag"), QStringLiteral("muted") },
                                       { QStringLiteral("on"), true } });
    m_ctx.live->applyProgramEdits();
    player->seek(1000);
    player->play();
    pump(500);
    auto *soundVoice = qobject_cast<MediaEngine *>(player->voice(sound));
    const bool muted = soundVoice && soundVoice->isMuted();
    edit(QStringLiteral("setTrack"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("title")) }, { QStringLiteral("flag"), QStringLiteral("solo") },
                                       { QStringLiteral("on"), true } });
    m_ctx.live->applyProgramEdits();
    player->seek(1600);
    pump(400);
    const bool soloBlack = brightest(capture(audienceWindow(), {}, &details)) <= kBlackThreshold;   // à 1,6 s, aucun titre : rien
    details.insert(QStringLiteral("trackControls"), QJsonObject { { QStringLiteral("waitsForOperator"), waitsForOperator },
                                                                  { QStringLiteral("applied"), applied }, { QStringLiteral("hidden"), trackHidden },
                                                                  { QStringLiteral("muted"), muted }, { QStringLiteral("soloOnly"), soloBlack } });
    player->pause();

    // Aperçu et programme : au même instant, la même composition (cadrage, échelle, position), à leurs tailles.
    edit(QStringLiteral("setTrack"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("title")) }, { QStringLiteral("flag"), QStringLiteral("solo") },
                                       { QStringLiteral("on"), false } });
    m_ctx.live->applyProgramEdits();
    m_ctx.live->selectItem(index);   // l'éditeur de la séquence s'ouvre, avec son aperçu
    pump(900);
    double coherence = 255.0;
    if (QQuickItem *preview = uiItem(QStringLiteral("sequencePreview")); preview && m_ctx.previewSequence) {
        m_ctx.previewSequence->seek(2600);
        player->seek(2600);
        // L'aperçu a son propre lecteur pour la vidéo : on attend qu'il ait livré l'image de cet instant.
        waitUntil([&] {
            auto *voice = qobject_cast<MediaEngine *>(m_ctx.previewSequence->voice(video));
            return voice && voice->isLoaded() && voice->framesDelivered() > 0 && qAbs(voice->position() - 2600) < 80;
        }, 5000);
        pump(500);
        const QImage programFrame = capture(audienceWindow(), QStringLiteral("p1-programme-2600.png"), &details);
        // Ce que l'opérateur voit dans l'aperçu de la régie : la fenêtre entière, recadrée sur l'aperçu.
        const QImage desk = capture(m_ctx.mainWindow, {}, &details);
        const qreal ratio = m_ctx.mainWindow->devicePixelRatio();
        const QRectF area = preview->mapRectToScene(QRectF(0, 0, preview->width(), preview->height()));
        const double side = qMin(area.width() / 16.0, area.height() / 9.0);
        const QRectF stage(area.center().x() - 8 * side, area.center().y() - 4.5 * side, 16 * side, 9 * side);
        const QImage previewFrame = desk.copy(QRect(qRound(stage.x() * ratio), qRound(stage.y() * ratio),
                                                    qRound(stage.width() * ratio), qRound(stage.height() * ratio)));
        previewFrame.save(QDir(m_options.outputDir).filePath(QStringLiteral("p1-apercu-2600.png")));
        coherence = difference(programFrame, previewFrame);
    }
    details.insert(QStringLiteral("previewVsProgram"), coherence);
    const bool coherent = coherence < 8.0;

    // Un média disparu est signalé : la sortie continue, l'avertissement nomme le média.
    QString goneId;
    QString goneMessage;
    const QString goneCopy = QDir(m_options.outputDir).filePath(QStringLiteral("mire-a-perdre.png"));
    QFile::remove(goneCopy);
    QFile::copy(sample(QStringLiteral("media/lyne-mire.png")), goneCopy);
    const bool goneImported = importMedia(goneCopy, false, &goneId, &goneMessage);
    edit(QStringLiteral("addMedia"), { { QStringLiteral("trackId"), trackOf.value(QStringLiteral("image")) }, { QStringLiteral("mediaId"), goneId },
                                       { QStringLiteral("start"), 3000 } });
    QFile::remove(goneCopy);
    m_ctx.live->applyProgramEdits();
    pump(300);
    const QStringList warnings = m_ctx.live->programWarnings();
    const bool missingSaid = goneImported && !warnings.isEmpty() && player->missing().size() == warnings.size() && player->isLoaded();
    details.insert(QStringLiteral("missingMedia"), QJsonArray::fromStringList(warnings));

    ok = ok && layered && keyframed && onTime && synced && blackShown && keptPlaying && seekShowsImage && pauseHolds && stopped
        && waitsForOperator && applied && trackHidden && muted && soloBlack && coherent && missingSaid;
    m_ctx.live->clearAll();
    m_ctx.live->setTextCleared(false);
    m_ctx.live->setMediaCleared(false);
    record(QStringLiteral("Séquence multipiste sur la vraie sortie : vidéo, image, texte animé par images clés, titre et son superposés "
                          "à l'instant voulu, synchronisés ; Noir sans arrêter la lecture ; recherche, pause, arrêt ; pistes masquée, "
                          "muette et en solo appliquées hors antenne ; aperçu fidèle au programme ; média disparu signalé"),
           ok, details);
}

// --- Critère 5 : noir et sécurité -------------------------------------------------------------

void SelfTest::stepBlackAndSafety()
{
    QJsonObject details;
    const int item = m_ctx.live->liveItem();
    const int slide = m_ctx.live->liveSlide();
    QJsonObject scratch;
    const QImage before = capture(audienceWindow(), {}, &scratch);

    m_ctx.live->setBlack(true);
    pump(300);
    const QImage black = capture(audienceWindow(), QStringLiteral("07-sortie-noir.png"), &details);
    const bool blackOk = !black.isNull() && brightest(black) <= kBlackThreshold;
    m_ctx.live->setBlack(false);
    pump(300);
    const QImage restored = capture(audienceWindow(), {}, &scratch);

    m_ctx.live->setSafety(true);
    pump(300);
    QJsonObject safetyDetails;
    const QImage safety = capture(audienceWindow(), QStringLiteral("08-sortie-securite.png"), &safetyDetails);
    const bool safetyOk = !safety.isNull() && brightest(safety) > kContentThreshold && difference(before, safety) > kDifferentImage;
    m_ctx.live->setSafety(false);
    pump(300);
    const QImage afterSafety = capture(audienceWindow(), {}, &scratch);

    const bool statePreserved = m_ctx.live->liveItem() == item && m_ctx.live->liveSlide() == slide;
    details.insert(QStringLiteral("restoredAfterBlack"), difference(before, restored));
    details.insert(QStringLiteral("restoredAfterSafety"), difference(before, afterSafety));
    details.insert(QStringLiteral("statePreserved"), statePreserved);

    record(QStringLiteral("Écran noir et diapositive de sécurité immédiats, sans perte de l'état"),
           blackOk && safetyOk && statePreserved && difference(before, restored) < kSameImage
               && difference(before, afterSafety) < kSameImage,
           details);
}

void SelfTest::stepStageDisplay()
{
    const QString name = QStringLiteral("Retour scène : contenu distinct de l'Assemblée, message, mode miroir");
    QQuickWindow *stage = m_ctx.stageOutput->view();
    if (!stage || !m_ctx.stageOutput->isActive()) {
        skip(name, QStringLiteral("aucun écran attribué au retour scène (un seul écran en plus de la régie)"));
        return;
    }

    QJsonObject details;
    m_ctx.stageDisplay->setMirror(false);
    pump(400);
    QJsonObject scratch;
    const QImage audience = capture(audienceWindow(), {}, &scratch);
    const QImage stageImage = capture(stage, QStringLiteral("09-retour-scene.png"), &details);
    const double distinct = difference(audience, stageImage);

    m_ctx.stageDisplay->setMessage(QStringLiteral("Encore 5 minutes"));
    pump(400);
    const QImage withMessage = capture(stage, QStringLiteral("10-retour-scene-message.png"), &scratch);
    const double messageChange = difference(stageImage, withMessage);
    m_ctx.stageDisplay->setMessage({});

    m_ctx.stageDisplay->setMirror(true);
    pump(500);
    const QImage mirrored = capture(stage, QStringLiteral("11-retour-scene-miroir.png"), &scratch);
    const double mirrorDifference = difference(audience, mirrored);
    m_ctx.stageDisplay->setMirror(false);
    pump(300);

    details.insert(QStringLiteral("stageScreen"), m_ctx.stageOutput->targetScreenName());
    details.insert(QStringLiteral("differenceFromAudience"), distinct);
    details.insert(QStringLiteral("changeWithMessage"), messageChange);
    details.insert(QStringLiteral("mirrorDifference"), mirrorDifference);
    record(name, brightest(stageImage) > kContentThreshold && distinct > kDifferentImage && messageChange > 1.0
                     && mirrorDifference < kDifferentImage,
           details);
}

void SelfTest::stepVideo()
{
    QJsonObject details;
    const int video = itemIndexOfKind(QStringLiteral("media"), 1);
    bool ok = m_ctx.live->goToItem(video);

    // La lecture démarre d'elle-même à la mise à l'antenne.
    const bool frames = waitUntil([this] { return m_ctx.media->framesDelivered() >= 10; }, 10000);
    pump(400);
    const QImage playing = capture(audienceWindow(), QStringLiteral("12-sortie-video.png"), &details);
    QJsonObject desk;
    capture(m_ctx.mainWindow, QStringLiteral("13-regie-video.png"), &desk);
    details.insert(QStringLiteral("framesDelivered"), m_ctx.media->framesDelivered());
    details.insert(QStringLiteral("frameInfo"), m_ctx.media->frameInfo());

    // La lecture se lit sans ouvrir de panneau : sur la ligne du déroulé au programme, et au retour scène avec le
    // temps qui reste. Les notes de régie s'y lisent aussi.
    // Parcours de l'arbre visuel : les lignes d'une liste n'ont pas la fenêtre pour parent objet.
    const auto visibleText = [](QQuickItem *root, const QString &objectName) {
        QStringList texts;
        QList<QQuickItem *> pending { root };
        while (!pending.isEmpty()) {
            QQuickItem *item = pending.takeLast();
            if (!item || !item->isVisible())
                continue;
            if (item->objectName() == objectName)
                texts << item->property("text").toString();
            pending << item->childItems();
        }
        return texts;
    };
    QQuickWindow *stage = m_ctx.stageOutput->isActive() ? m_ctx.stageOutput->view() : nullptr;
    const QString notes = QStringLiteral("Lancer le son à la fin du chant");
    m_ctx.studio->setItemField(video, QStringLiteral("notes"), notes);
    pump(300);
    const QStringList playingRow = visibleText(m_ctx.mainWindow->contentItem(), QStringLiteral("rundownPlayback"));
    const QStringList playingStage = visibleText(stage ? stage->contentItem() : nullptr, QStringLiteral("stagePlaybackTime"));
    const QStringList notesShown = visibleText(m_ctx.mainWindow->contentItem(), QStringLiteral("rundownNotes"));
    details.insert(QStringLiteral("rundownWhilePlaying"), playingRow.join(QStringLiteral(" | ")));
    details.insert(QStringLiteral("stageWhilePlaying"), playingStage.join(QStringLiteral(" | ")));
    details.insert(QStringLiteral("rundownNotes"), notesShown.join(QStringLiteral(" | ")));
    if (stage)
        capture(stage, QStringLiteral("13b-retour-scene-lecture.png"), &desk);
    const bool playbackShown = playingRow.size() == 1 && playingRow.constFirst().startsWith(QStringLiteral("▶ −0:0"))
        && playingRow.constFirst().endsWith(QStringLiteral("En lecture"))
        && (!stage || (playingStage.size() == 1 && playingStage.constFirst().startsWith(QStringLiteral("−0:0"))));
    const bool notesInRundown = notesShown.contains(QStringLiteral("✎ ") + notes);
    details.insert(QStringLiteral("playbackShown"), playbackShown);
    details.insert(QStringLiteral("notesInRundown"), notesInRundown);

    m_ctx.media->pause();
    pump(200);
    const bool paused = m_ctx.media->stateName() == QLatin1String("paused");
    const QStringList pausedRow = visibleText(m_ctx.mainWindow->contentItem(), QStringLiteral("rundownPlayback"));
    details.insert(QStringLiteral("rundownWhilePaused"), pausedRow.join(QStringLiteral(" | ")));
    const bool pauseShown = pausedRow.size() == 1 && pausedRow.constFirst().startsWith(QStringLiteral("❚❚ −0:0"))
        && pausedRow.constFirst().endsWith(QStringLiteral("En pause"));
    const bool resumed = m_ctx.media->play();
    m_ctx.studio->setItemField(video, QStringLiteral("notes"), QString());

    // « Effacer média » retire la vidéo de l'antenne et arrête la lecture.
    m_ctx.live->setMediaCleared(true);
    pump(400);
    QJsonObject scratch;
    const QImage cleared = capture(audienceWindow(), {}, &scratch);
    const bool clearedOk = !m_ctx.media->isLoaded() && brightest(cleared) <= kBlackThreshold;
    m_ctx.live->setMediaCleared(false);
    const bool back = waitUntil([this] { return m_ctx.media->isLoaded(); }, 6000);

    details.insert(QStringLiteral("autoplay"), frames);
    details.insert(QStringLiteral("pause"), paused);
    details.insert(QStringLiteral("pauseShown"), pauseShown);
    details.insert(QStringLiteral("clearMedia"), clearedOk);
    details.insert(QStringLiteral("mediaBackAfterClear"), back);
    m_ctx.media->stop();

    record(QStringLiteral("Vidéo à l'antenne : lecture automatique, pause, effacement du média ; état de lecture et temps restant "
                          "dans le déroulé et au retour scène, notes de régie dans le déroulé"),
           ok && frames && brightest(playing) > kContentThreshold && paused && resumed && clearedOk && back
               && playbackShown && pauseShown && notesInRundown, details);
}

// --- Charge mesurée (phase 1) : cadence de chaque fenêtre et retard du fil principal ---------------------------------
// Chaque fenêtre redessine en continu pendant la mesure (FrameClock, mode continu) : on mesure ce qu'elle tient, pas
// seulement ce qui bouge. Les seuils échouent l'essai ; les chiffres sont gardés dans le rapport.

void SelfTest::stepMeasuredLoad()
{
    const QString name = QStringLiteral("Charge mesurée : vidéo 1080p60 en boucle, transitions enchaînées, titre animé — cadence de "
                                        "l'Assemblée, du retour scène et de la régie, retard du fil principal");
    QQuickWindow *audience = audienceWindow();
    if (!audience) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée"));
        return;
    }
    QJsonObject details;
    struct Probe {
        QString name;
        std::unique_ptr<FrameClock> clock;
    };
    std::vector<Probe> probes;
    const auto addProbe = [&](const QString &label, QQuickWindow *window) {
        if (!window)
            return;
        Probe probe { label, std::make_unique<FrameClock>() };
        probe.clock->attach(window);
        probes.push_back(std::move(probe));
    };
    addProbe(QStringLiteral("assemblee"), audience);
    addProbe(QStringLiteral("retourScene"), m_ctx.stageOutput->isActive() ? m_ctx.stageOutput->view() : nullptr);
    addProbe(QStringLiteral("regie"), m_ctx.mainWindow);
    MainThreadWatchdog watchdog;

    // Deux niveaux. Garde-fous (échouent l'essai) : pas pire qu'aujourd'hui, avec de la marge — par fenêtre au moins
    // 45 images/s, 99e centile sous 50 ms, aucune au-delà de 100 ms ; fil principal : 99e centile sous 40 ms, aucun
    // retard au-delà de 150 ms. Objectifs (notés, pas encore atteints partout) : par fenêtre 99e centile sous 25 ms
    // (une période et demie : à 60 images/s régulières, il vaut 20 à 21 ms, simple battement de l'écran),
    // au plus 1 % d'images en retard et aucune au-delà de 50 ms ; fil principal sans retard au-delà de 50 ms.
    // Avec la vidéo 1080p60, la part d'images en retard varie d'un passage à l'autre (de 1 % à 22 % constatés) :
    // c'est un objectif de la phase 3 (images vidéo hors du fil principal), pas encore un garde-fou.
    QStringList failures;
    QStringList objectivesMissed;
    // Une mesure : chaque fenêtre en rendu continu, le fil principal surveillé, la charge de la machine et le temps de
    // calcul de Lyne notés (pour distinguer « Lyne est lent » de « le Mac était occupé »).
    struct Attempt {
        QJsonObject result;
        QStringList guards;
        QStringList objectives;
    };
    const auto measureOnce = [&](const QString &scenario, int durationMs, const std::function<void()> &during) {
        Attempt attempt;
        double load[1] = { 0 };
        getloadavg(load, 1);
        rusage usageBefore {};
        getrusage(RUSAGE_SELF, &usageBefore);
        for (Probe &probe : probes)
            probe.clock->start(true);
        watchdog.start(10);
        QElapsedTimer clock;
        clock.start();
        if (during)
            during();
        while (clock.elapsed() < durationMs)
            pump(50);
        watchdog.stop();
        const qint64 wallMs = clock.elapsed();
        rusage usageAfter {};
        getrusage(RUSAGE_SELF, &usageAfter);
        const auto cpuMs = [](const rusage &u) {
            return (u.ru_utime.tv_sec + u.ru_stime.tv_sec) * 1000.0 + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1000.0;
        };
        attempt.result.insert(QStringLiteral("chargeMachine1min"), std::round(load[0] * 100) / 100);
        attempt.result.insert(QStringLiteral("cpuLynePourcent"), std::round((cpuMs(usageAfter) - cpuMs(usageBefore)) / qMax<qint64>(1, wallMs) * 1000) / 10);
        for (Probe &probe : probes) {
            probe.clock->stop();
            const FrameClock::Stats stats = probe.clock->stats();
            attempt.result.insert(probe.name, stats.toJson());
            const QString summary = QStringLiteral("%1/%2 : %3 images, %4 % en retard, p99 %5 ms, max %6 ms")
                                        .arg(scenario, probe.name).arg(stats.frames).arg(stats.lateShare * 100, 0, 'f', 1)
                                        .arg(stats.p99Ms, 0, 'f', 1).arg(stats.maxMs, 0, 'f', 1);
            if (stats.frames < 30 || stats.fps < 45.0 || stats.p99Ms > 50.0 || stats.maxMs > 100.0)
                attempt.guards << summary;
            else if (stats.p99Ms > 25.0 || stats.over50 > 0 || stats.lateShare > 0.01)
                attempt.objectives << summary;
        }
        const MainThreadWatchdog::Stats main = watchdog.stats();
        attempt.result.insert(QStringLiteral("filPrincipal"), main.toJson());
        const QString mainSummary = QStringLiteral("%1/fil principal : p99 %2 ms, max %3 ms").arg(scenario).arg(main.p99Ms, 0, 'f', 1).arg(main.maxMs, 0, 'f', 1);
        if (main.p99Ms > 40.0 || main.maxMs > 150.0)
            attempt.guards << mainSummary;
        else if (main.over50 > 0)
            attempt.objectives << mainSummary;
        return attempt;
    };
    // Un garde-fou manqué est remesuré une fois (scène remise au départ) : l'échec ne compte que si les deux manquent.
    const auto measure = [&](const QString &scenario, int durationMs, const std::function<void()> &prepare,
                             const std::function<void()> &during) {
        if (prepare)
            prepare();
        Attempt attempt = measureOnce(scenario, durationMs, during);
        if (!attempt.guards.isEmpty()) {
            details.insert(scenario + QStringLiteral("_essai1"), attempt.result);
            details.insert(scenario + QStringLiteral("_essai1_gardeFous"), attempt.guards.join(QStringLiteral(" | ")));
            if (prepare)
                prepare();
            attempt = measureOnce(scenario, durationMs, during);
        }
        failures << attempt.guards;
        objectivesMissed << attempt.objectives;
        details.insert(scenario, attempt.result);
    };

    // Les éléments ajoutés sont retrouvés par leur identifiant : un ajout peut décaler les positions des autres.
    QStringList idsBefore;
    for (const ServiceItem &item : m_ctx.document->service().items)
        idsBefore << item.id;
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    QStringList added;
    const auto idAt = [this](int index) { return m_ctx.document->service().items.value(index).id; };

    // 1. Vidéo 1080p à 60 images/s, en boucle, au programme.
    QString mediaId;
    QString message;
    if (importMedia(sample(QStringLiteral("media/lyne-mire-1080p60.mp4")), false, &mediaId, &message)) {
        const int video = m_ctx.studio->addMedia(mediaId);
        if (video >= 0) {
            added << idAt(video);
            m_ctx.studio->setItemField(video, QStringLiteral("loop"), true);
            m_ctx.live->goToItem(video);
            waitUntil([this] { return m_ctx.media->framesDelivered() >= 30; }, 8000);
            const int framesBefore = m_ctx.media->framesDelivered();
            measure(QStringLiteral("video1080p60"), 6000, {}, {});
            details.insert(QStringLiteral("videoFramesDelivered"), m_ctx.media->framesDelivered() - framesBefore);
            details.insert(QStringLiteral("videoFrameInfo"), m_ctx.media->frameInfo());
        }
    } else {
        failures << QStringLiteral("mire 1080p60 non importée : %1").arg(message);
    }

    // 2. Transitions enchaînées sur un chant (fondus du thème), une toutes les 600 ms.
    const int song = itemIndexOfKind(QStringLiteral("song"));
    if (song >= 0) {
        measure(QStringLiteral("transitions"), 5000, [this, song] { m_ctx.live->goTo(song, 0); pump(300); }, [this] {
            for (int i = 0; i < 8; ++i) {
                (i % 2 == 0) ? m_ctx.live->next() : m_ctx.live->previous();
                pump(600);
            }
        });
    }

    // 3. Titre animé : ouverture de prédication (masque, montée, fondus).
    const int title = m_ctx.studio->addTitle(QStringLiteral("sermon-opening"),
                                             { { QStringLiteral("series"), QStringLiteral("Série d'essai") },
                                               { QStringLiteral("title"), QStringLiteral("Mesurer la cadence") },
                                               { QStringLiteral("speaker"), QStringLiteral("Équipe Lyne") } });
    if (title >= 0) {
        added << idAt(title);
        const QString titleId = idAt(title);
        // L'animation se rejoue à chaque essai : on repasse par le chant, puis le titre revient au programme.
        measure(QStringLiteral("titreAnime"), 3000, [this, song, titleId, &idAt] {
            if (song >= 0)
                m_ctx.live->goTo(song, 0);
            pump(300);
            for (qsizetype i = 0; i < m_ctx.document->service().items.size(); ++i) {
                if (idAt(int(i)) == titleId)
                    m_ctx.live->goToItem(int(i));
            }
        }, {});
    }

    // Le service, le lecteur et la bibliothèque redeviennent ce qu'ils étaient (les étapes suivantes s'en servent).
    m_ctx.media->stop();
    m_ctx.media->setLooping(false);
    for (const QString &id : std::as_const(added)) {
        const auto &items = m_ctx.document->service().items;
        for (qsizetype i = 0; i < items.size(); ++i) {
            if (items.at(i).id == id) {
                m_ctx.studio->removeItem(int(i));
                break;
            }
        }
    }
    m_ctx.media->unload();
    if (!mediaId.isEmpty())
        m_ctx.studio->deleteMedia(mediaId);
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(500);
    QStringList idsAfter;
    for (const ServiceItem &item : m_ctx.document->service().items)
        idsAfter << item.id;
    const bool restored = idsAfter == idsBefore;
    details.insert(QStringLiteral("serviceRestored"), restored);
    details.insert(QStringLiteral("failures"), failures.join(QStringLiteral(" | ")));
    details.insert(QStringLiteral("objectivesMissed"), objectivesMissed.join(QStringLiteral(" | ")));
    record(name, failures.isEmpty() && restored, details);
}

// --- Thème composé (T1) : zones, calques et zone libre, vus sur la vraie sortie ------------------------------------

void SelfTest::stepThemeLayout()
{
    const QString name = QStringLiteral("Thème composé : zone du verset, image, cadre et zone libre {reference} dessinés sur la vraie "
                                        "sortie ; passage et thème rendus ensuite");
    QQuickWindow *output = audienceWindow();
    const int bible = itemIndexOfKind(QStringLiteral("bible"));
    if (!output || bible < 0 || m_imageId.isEmpty()) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de passage ni d'image dans le service d'essai"));
        return;
    }
    QJsonObject details;
    const auto region = [](const QImage &image, double x, double y, double w, double h) {
        return image.copy(QRect(int(x * image.width()), int(y * image.height()), int(w * image.width()), int(h * image.height())));
    };
    // Part des pixels proches d'une couleur (écart par composante).
    const auto share = [](const QImage &image, const QColor &color, int tolerance) {
        const QImage small = image.scaled(qMax(1, image.width() / 4), qMax(1, image.height() / 4)).convertToFormat(QImage::Format_RGB32);
        int near = 0;
        for (int y = 0; y < small.height(); ++y) {
            for (int x = 0; x < small.width(); ++x) {
                const QColor c = small.pixelColor(x, y);
                near += qAbs(c.red() - color.red()) <= tolerance && qAbs(c.green() - color.green()) <= tolerance
                        && qAbs(c.blue() - color.blue()) <= tolerance ? 1 : 0;
            }
        }
        return double(near) / qMax(1, small.width() * small.height());
    };

    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    m_ctx.live->goToItem(bible);
    pump(800);
    QJsonObject scratch;
    const QImage before = capture(output, {}, &scratch);

    const QString theme = m_ctx.studio->duplicateTheme(themes::kNight, QStringLiteral("Thème composé d'essai"));
    bool ok = !theme.isEmpty();
    ok = ok && m_ctx.studio->setThemeValue(theme, QStringLiteral("zones"), QVariantMap { { QStringLiteral("scripture"), QVariantMap {
        { QStringLiteral("body"), QVariantMap { { "x", 0.1 }, { "y", 0.5 }, { "w", 0.8 }, { "h", 0.3 }, { "valign", "top" } } } } } });
    ok = ok && m_ctx.studio->setThemeValue(theme, QStringLiteral("layers"), QVariantList {
        QVariantMap { { "id", "photo" }, { "type", "image" }, { "mediaId", m_imageId }, { "fit", "cover" },
                      { "x", 0.0 }, { "y", 0.0 }, { "w", 1.0 }, { "h", 0.35 } },
        QVariantMap { { "id", "cadre" }, { "type", "shape" }, { "x", 0.05 }, { "y", 0.86 }, { "w", 0.9 }, { "h", 0.08 },
                      { "color", "#f2a31b" }, { "radius", 20 } } });
    ok = ok && m_ctx.studio->setThemeValue(theme, QStringLiteral("freeTexts"), QVariantList {
        QVariantMap { { "id", "ref" }, { "text", "{reference}" }, { "x", 0.05 }, { "y", 0.38 }, { "w", 0.6 }, { "h", 0.09 },
                      { "style", QVariantMap { { "size", 56 }, { "weight", 700 }, { "color", "#ffffff" } } } } });
    ok = ok && m_ctx.studio->setItemField(bible, QStringLiteral("themeId"), theme);
    m_ctx.live->goToItem(bible);
    pump(1200);
    const QImage after = capture(output, QStringLiteral("t1-theme-compose.png"), &details);

    const double frameAmber = share(region(after, 0.07, 0.875, 0.86, 0.05), QColor("#f2a31b"), 40);
    const double imageChange = difference(region(before, 0, 0, 1, 0.33), region(after, 0, 0, 1, 0.33));
    const double freeTextWhite = share(region(after, 0.05, 0.38, 0.6, 0.09), QColor(Qt::white), 60);
    const double bodyWhite = share(region(after, 0.1, 0.5, 0.8, 0.3), QColor(Qt::white), 60);
    const double aboveZoneWhite = share(region(after, 0.1, 0.36, 0.8, 0.02), QColor(Qt::white), 60);
    details.insert(QStringLiteral("frameAmberShare"), frameAmber);
    details.insert(QStringLiteral("imageChange"), imageChange);
    details.insert(QStringLiteral("freeTextWhiteShare"), freeTextWhite);
    details.insert(QStringLiteral("bodyWhiteShare"), bodyWhite);
    const QVariantMap shown = m_ctx.live->programSlide();
    details.insert(QStringLiteral("themeTexts"), QJsonArray::fromVariantList(shown.value(QStringLiteral("themeTexts")).toList()));
    const bool drawn = frameAmber > 0.8 && imageChange > kDifferentImage && freeTextWhite > 0.01 && bodyWhite > 0.01
        && shown.value(QStringLiteral("themeTexts")).toList().value(0).toMap().value(QStringLiteral("text")).toString().contains(QLatin1Char(':'));
    details.insert(QStringLiteral("aboveZoneWhiteShare"), aboveZoneWhite);

    // Le passage reprend son thème et ses diapositives (annulation), le thème d'essai disparaît.
    const bool undone = m_ctx.studio->undo();
    const bool deleted = m_ctx.studio->deleteTheme(theme);
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(400);
    details.insert(QStringLiteral("restored"), undone && deleted);
    record(name, ok && drawn && undone && deleted, details);
}

// --- Composition en direct (M2) : fond épinglé sous un passage en bandeau, vidéo jamais rechargée ---------------------

void SelfTest::stepPinnedBackground()
{
    const QString name = QStringLiteral("Fond épinglé : une vidéo reste sous un passage biblique en bandeau ; les diapositives changent, "
                                        "la vidéo n'est jamais rechargée ni interrompue, seul le texte change ; détachée, chaque diapositive "
                                        "retrouve son fond");
    QQuickWindow *output = audienceWindow();
    int item = itemIndexOfKind(QStringLiteral("bible"));
    if (item >= 0 && m_ctx.document->service().items.at(item).slides.size() < 2)
        item = itemIndexOfKind(QStringLiteral("song"));
    if (!output || item < 0 || m_videoId.isEmpty()) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de passage ni de vidéo dans le service d'essai"));
        return;
    }
    QJsonObject details;
    const auto region = [](const QImage &image, double x, double y, double w, double h) {
        return image.copy(QRect(int(x * image.width()), int(y * image.height()), int(w * image.width()), int(h * image.height())));
    };
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    // Le passage prend le thème « Sous-titres » : le texte en bandeau, en bas de l'image.
    const bool themed = m_ctx.studio->setItemField(item, QStringLiteral("themeId"), themes::kSubtitles);
    m_ctx.live->goTo(item, 0);
    pump(400);
    int sourceChanges = 0;
    const QMetaObject::Connection counter = connect(m_ctx.media, &MediaEngine::sourceChanged, this, [&] { ++sourceChanges; });
    const bool pinned = m_ctx.live->pinBackground(m_videoId);
    const bool playing = waitUntil([this] { return m_ctx.media->isPlaying() && m_ctx.media->framesDelivered() > 10; }, 8000);
    pump(600);
    const int changesAfterPin = sourceChanges;
    QJsonObject scratch;
    const QImage first = capture(output, QStringLiteral("m2-fond-epingle-1.png"), &details);
    const qint64 framesBefore = m_ctx.media->framesDelivered();
    QElapsedTimer clock;
    clock.start();

    // Trois changements de diapositive : la vidéo continue, le texte du bandeau change.
    QStringList labels;
    bool stillPlaying = true;
    for (int i = 0; i < 3; ++i) {
        const int slides = int(m_ctx.document->service().items.at(item).slides.size());
        m_ctx.live->goTo(item, (i + 1) % slides);
        pump(700);
        stillPlaying = stillPlaying && m_ctx.media->isPlaying();
        labels << m_ctx.live->liveSlideLabel();
    }
    const QImage last = capture(output, QStringLiteral("m2-fond-epingle-2.png"), &scratch);
    const double seconds = clock.elapsed() / 1000.0;
    const qint64 framesDuring = m_ctx.media->framesDelivered() - framesBefore;
    const double bandChange = difference(region(first, 0.05, 0.78, 0.9, 0.16), region(last, 0.05, 0.78, 0.9, 0.16));
    QImage blackArea(region(first, 0, 0, 1, 0.6).size(), QImage::Format_RGB32);
    blackArea.fill(Qt::black);
    const double videoArea = difference(region(first, 0, 0, 1, 0.6), blackArea);
    const bool layerShown = [&] {
        QQuickItem *layer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("pinnedBackgroundLayer"));
        return layer && layer->isVisible();
    }();
    details.insert(QStringLiteral("themed"), themed);
    details.insert(QStringLiteral("pinned"), pinned);
    details.insert(QStringLiteral("sourceChangesAfterPin"), sourceChanges - changesAfterPin);
    details.insert(QStringLiteral("framesDuringSlideChanges"), framesDuring);
    details.insert(QStringLiteral("seconds"), seconds);
    details.insert(QStringLiteral("labels"), labels.join(QStringLiteral(" | ")));
    details.insert(QStringLiteral("bandChange"), bandChange);
    details.insert(QStringLiteral("videoAreaBrightness"), videoArea);
    details.insert(QStringLiteral("pinnedLayerShown"), layerShown);
    // Au moins 20 images par seconde livrées pendant les changements : la lecture n'a jamais repris de zéro.
    const bool continuous = sourceChanges - changesAfterPin == 0 && stillPlaying && framesDuring >= qint64(seconds * 20);

    // Détaché : la diapositive retrouve son fond ; le lecteur s'arrête (la diapositive n'a pas de vidéo).
    m_ctx.live->unpinBackground();
    pump(500);
    const bool unpinned = m_ctx.live->pinnedBackground().isEmpty() && !m_ctx.media->isPlaying();
    details.insert(QStringLiteral("unpinned"), unpinned);
    disconnect(counter);

    // Le passage reprend son thème, l'antenne sa position.
    if (themed)
        m_ctx.studio->undo();
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(400);
    record(name, themed && pinned && playing && continuous && layerShown && bandChange > 1.0 && videoArea > 20.0 && unpinned, details);
}

// --- Composition en direct (M3) : bande défilante, continue à travers les changements de diapositive ---------------

void SelfTest::stepTicker()
{
    const QString name = QStringLiteral("Bande défilante : chaque message avance de façon continue sur la vraie sortie, à la vitesse "
                                        "réglée, sans saut ni redépart quand les diapositives changent ; cadence de l'Assemblée mesurée");
    QQuickWindow *output = audienceWindow();
    const int song = itemIndexOfKind(QStringLiteral("song"));
    if (!output || song < 0) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de chant dans le service d'essai"));
        return;
    }
    QJsonObject details;
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    m_ctx.live->goTo(song, 0);
    m_ctx.live->setTickerMessages(QStringLiteral("Bienvenue à toutes et à tous\nRepas partagé dimanche à midi dans la grande salle"));
    m_ctx.live->setTickerOption(QStringLiteral("speed"), 240);
    const bool shown = m_ctx.live->setTickerShown(true);
    // Pointeur gardé : la couche se charge à la demande et peut être recréée pendant l'essai (sinon, pointeur sur un
    // objet détruit : plantage constaté le 16 décembre 2026) ; on la cherche de nouveau quand elle a disparu.
    QPointer<QQuickItem> layer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("tickerLayer"));
    pump(600);

    FrameClock clock;
    clock.attach(output);
    clock.start(false);   // la bande redessine elle-même à chaque image
    // Positions relevées pendant ~3 s, trois changements de diapositive en chemin.
    struct Sample { qint64 at; int seq; double x; };
    QList<Sample> samples;
    QElapsedTimer timer;
    timer.start();
    int changes = 0;
    while (timer.elapsed() < 3200) {
        pump(40);
        const qint64 now = SceneClock::nowMs();
        if (!layer)
            layer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("tickerLayer"));
        for (const QVariant &piece : layer ? layer->property("pieces").toList() : QVariantList())
            samples.append({ now, piece.toMap().value(QStringLiteral("seq")).toInt(), piece.toMap().value(QStringLiteral("x")).toDouble() });
        if (timer.elapsed() > (changes + 1) * 800 && changes < 3) {
            m_ctx.live->goTo(song, (changes + 1) % int(m_ctx.document->service().items.at(song).slides.size()));
            ++changes;
        }
    }
    clock.stop();
    QJsonObject scratch;
    const QImage frame = capture(output, QStringLiteral("m3-bande-defilante.png"), &details);

    // Pour chaque message : il ne recule jamais, ne saute jamais de plus de 0,3 s de course, et sa vitesse moyenne est
    // celle qui est réglée (240 px/s, à 15 % près : les relevés ne tombent pas pile sur les images).
    QHash<int, QList<Sample>> bySeq;
    for (const Sample &sample : std::as_const(samples))
        bySeq[sample.seq].append(sample);
    bool monotonic = true;
    double maxStep = 0;
    double speedSum = 0;
    int speedCount = 0;
    for (auto it = bySeq.constBegin(); it != bySeq.constEnd(); ++it) {
        const QList<Sample> &list = it.value();
        for (qsizetype i = 1; i < list.size(); ++i) {
            const double step = list.at(i - 1).x - list.at(i).x;
            monotonic = monotonic && step >= -0.5;
            maxStep = qMax(maxStep, step - 240.0 * (list.at(i).at - list.at(i - 1).at) / 1000.0);
        }
        if (list.size() > 10 && list.constLast().at > list.constFirst().at) {
            speedSum += (list.constFirst().x - list.constLast().x) * 1000.0 / (list.constLast().at - list.constFirst().at);
            ++speedCount;
        }
    }
    const double speed = speedCount > 0 ? speedSum / speedCount : 0;
    const FrameClock::Stats stats = clock.stats();
    QImage band = frame.copy(QRect(0, int(frame.height() * 0.92), frame.width(), int(frame.height() * 0.08)));
    double bright = 0;
    for (int x = 0; x < band.width(); x += 4) {
        for (int y = 0; y < band.height(); y += 4)
            bright = qMax(bright, double(qGray(band.pixel(x, y))));
    }
    details.insert(QStringLiteral("shown"), shown);
    details.insert(QStringLiteral("samples"), int(samples.size()));
    details.insert(QStringLiteral("messagesSeen"), int(bySeq.size()));
    details.insert(QStringLiteral("slideChanges"), changes);
    details.insert(QStringLiteral("monotonic"), monotonic);
    details.insert(QStringLiteral("maxExtraStepPx"), maxStep);
    details.insert(QStringLiteral("measuredSpeed"), speed);
    details.insert(QStringLiteral("frames"), stats.toJson());
    details.insert(QStringLiteral("bandBrightest"), bright);

    m_ctx.live->setTickerShown(false);
    m_ctx.live->setTickerOption(QStringLiteral("speed"), 120);
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(300);
    record(name, shown && layer && samples.size() > 40 && changes == 3 && monotonic && maxStep < 0.3 * 240
                     && qAbs(speed - 240) < 36 && stats.fps >= 45 && bright > 180, details);
}

// --- Régie à deux pistes (R3) : un bandeau par-dessus la base, qui reste visible --------------------------------

void SelfTest::stepBand()
{
    const QString name = QStringLiteral("Bandeau sur la vraie sortie : une diapositive de chant passe en bas de l'image par-dessus un média "
                                        "en base, qui reste visible au-dessus ; le texte du bandeau est lisible ; la base ne bouge pas ; "
                                        "retiré, le bas de l'image redevient la base");
    QQuickWindow *output = audienceWindow();
    const int song = itemIndexOfKind(QStringLiteral("song"));
    const int media = itemIndexOfKind(QStringLiteral("media"));
    if (!output || song < 0 || media < 0) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de chant ni de média dans le service d'essai"));
        return;
    }
    QJsonObject details;
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    m_ctx.live->goTo(media, 0);
    pump(900);
    const bool shown = m_ctx.live->showBand(song, 0);
    QQuickItem *layer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("bandLayer"));
    pump(700);
    const QImage with = capture(output, QStringLiteral("r3-bandeau.png"), &details);
    const bool baseKept = m_ctx.live->liveItem() == media;
    const bool layerVisible = layer && layer->isVisible() && layer->opacity() > 0.99;
    m_ctx.live->hideBand();
    pump(700);
    QJsonObject scratch;
    const QImage without = capture(output, QStringLiteral("r3-sans-bandeau.png"), &scratch);

    // Mesures sur une grille : luminosité moyenne, plus claire et plus sombre, dans une bande horizontale.
    struct Stats { double mean = 0; int brightest = 0; int darkest = 255; };
    const auto measure = [](const QImage &image, double top, double bottom) {
        Stats stats;
        int count = 0;
        if (image.isNull())
            return stats;
        for (int y = int(image.height() * top); y < int(image.height() * bottom); y += 3) {
            for (int x = 0; x < image.width(); x += 3) {
                const int gray = qGray(image.pixel(x, y));
                stats.mean += gray;
                stats.brightest = qMax(stats.brightest, gray);
                stats.darkest = qMin(stats.darkest, gray);
                ++count;
            }
        }
        stats.mean = count > 0 ? stats.mean / count : 0;
        return stats;
    };
    const Stats bandWith = measure(with, 0.76, 0.92);
    const Stats bandWithout = measure(without, 0.76, 0.92);
    const Stats topWith = measure(with, 0.10, 0.60);
    details.insert(QStringLiteral("shown"), shown);
    details.insert(QStringLiteral("layerVisible"), layerVisible);
    details.insert(QStringLiteral("baseKept"), baseKept);
    details.insert(QStringLiteral("bandMean"), bandWith.mean);
    details.insert(QStringLiteral("bandMeanWithout"), bandWithout.mean);
    details.insert(QStringLiteral("bandBrightest"), bandWith.brightest);
    details.insert(QStringLiteral("bandDarkest"), bandWith.darkest);
    details.insert(QStringLiteral("topMean"), topWith.mean);

    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(300);
    // Le bandeau assombrit le bas (fond à 80 %) et y pose du texte clair ; au-dessus, la base reste visible.
    record(name, shown && baseKept && layerVisible && bandWith.brightest > 200 && bandWith.darkest < 70 && topWith.mean > 30
                     && bandWith.mean < bandWithout.mean - 10, details);
}

// --- Régie à deux pistes (R5) : incrustation sous le texte, deux vidéos à la fois ------------------------------

void SelfTest::stepPip()
{
    const QString name = QStringLiteral("Incrustation sur la vraie sortie : posée sur les lignes d'un chant, elle passe dessous (le texte "
                                        "reste lisible par-dessus) ; deux vidéos à la fois (base et incrustation, chacune son lecteur) "
                                        "gardent la cadence de la sortie, et l'incrustation défile ; son son, coupé par défaut, "
                                        "sort à l'antenne une fois activé, se tait en répétition et quand on le coupe");
    QQuickWindow *output = audienceWindow();
    const int song = itemIndexOfKind(QStringLiteral("song"));
    if (!output || song < 0 || !m_ctx.sources) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de chant dans le service d'essai"));
        return;
    }
    QJsonObject details;
    QJsonObject scratch;
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();

    // 1. Sur le texte : une image rouge unie au milieu de la diapositive du chant, là où sont ses lignes.
    const QString redPath = QDir(m_options.outputDir).filePath(QStringLiteral("incrustation-rouge.png"));
    QImage red(320, 180, QImage::Format_RGB32);
    red.fill(QColor(220, 0, 0));
    red.save(redPath);
    MediaAsset redAsset;
    redAsset.name = QStringLiteral("Rouge d'essai (incrustation)");
    redAsset.kind = QStringLiteral("image");
    redAsset.path = redPath;
    const bool saved = m_ctx.library->saveMedia(redAsset);
    m_ctx.live->goTo(song, 0);
    m_ctx.live->setPipRect(0.2, 0.25, 0.6, 0.5);
    const bool shownImage = saved && m_ctx.live->showPip(redAsset.id);
    pump(900);
    const QImage over = capture(output, QStringLiteral("r5-incrustation-sous-le-texte.png"), &details);
    int redCount = 0;
    int whiteCount = 0;
    int total = 0;
    const QRect inside(int(over.width() * 0.22), int(over.height() * 0.27), int(over.width() * 0.56), int(over.height() * 0.46));
    for (int y = inside.top(); !over.isNull() && y < inside.bottom(); y += 2) {
        for (int x = inside.left(); x < inside.right(); x += 2) {
            const QColor colour = over.pixelColor(x, y);
            ++total;
            if (colour.red() > 170 && colour.green() < 70 && colour.blue() < 70)
                ++redCount;
            if (colour.red() > 200 && colour.green() > 200 && colour.blue() > 200)
                ++whiteCount;
        }
    }
    const double redShare = total > 0 ? double(redCount) / total : 0;
    const double whiteShare = total > 0 ? double(whiteCount) / total : 0;

    // 2. Deux vidéos : la base (mire 1080p60, lecteur du programme, en boucle) et l'incrustation (mire H.264, son propre
    // lecteur). La base à 60 images/s fait redessiner la sortie à chaque image : sa cadence se mesure.
    const auto videoAsset = [this](const QString &file) {
        for (const MediaAsset &asset : m_ctx.library->media()) {
            if (asset.kind == QLatin1String("video") && asset.path.endsWith(file) && QFileInfo::exists(asset.path))
                return asset.id;
        }
        QString id;
        QString message;
        return importMedia(sample(QStringLiteral("media/") + file), false, &id, &message) ? id : QString();
    };
    const QString baseVideo = videoAsset(QStringLiteral("lyne-mire-1080p60.mp4"));
    const QString pipVideo = videoAsset(QStringLiteral("lyne-mire-h264-aac.mp4"));
    QString addedId;
    const int added = baseVideo.isEmpty() ? -1 : m_ctx.studio->addMedia(baseVideo);
    if (added >= 0) {
        addedId = m_ctx.document->service().items.at(added).id;
        m_ctx.studio->setItemField(added, QStringLiteral("loop"), true);
        m_ctx.live->goToItem(added);
        waitUntil([this] { return m_ctx.media->framesDelivered() >= 30; }, 8000);
    }
    m_ctx.live->setPipRect(0.62, 0.06, 0.34, 0.34);
    const bool shownVideo = !pipVideo.isEmpty() && m_ctx.live->showPip(pipVideo);
    pump(1500);
    const QUrl url(m_ctx.live->pipMap().value(QStringLiteral("source")).toString());
    const int framesBefore = m_ctx.sources->framesOf(url);
    FrameClock clock;
    clock.attach(output);
    clock.start(false);
    const QImage first = capture(output, QString(), &scratch);
    pump(3000);
    const QImage second = capture(output, QStringLiteral("r5-deux-videos.png"), &details);
    clock.stop();
    const int framesAfter = m_ctx.sources->framesOf(url);
    double change = 0;
    int samples = 0;
    const QRect pipArea(int(first.width() * 0.63), int(first.height() * 0.07), int(first.width() * 0.32), int(first.height() * 0.32));
    for (int y = pipArea.top(); !first.isNull() && !second.isNull() && y < pipArea.bottom(); y += 3) {
        for (int x = pipArea.left(); x < pipArea.right(); x += 3) {
            change += qAbs(qGray(first.pixel(x, y)) - qGray(second.pixel(x, y)));
            ++samples;
        }
    }
    change = samples > 0 ? change / samples : 0;
    const FrameClock::Stats stats = clock.stats();
    details.insert(QStringLiteral("shownImage"), shownImage);
    details.insert(QStringLiteral("redShare"), redShare);
    details.insert(QStringLiteral("whiteShareOverPip"), whiteShare);
    details.insert(QStringLiteral("shownVideo"), shownVideo);
    details.insert(QStringLiteral("pipFramesIn3s"), framesAfter - framesBefore);
    details.insert(QStringLiteral("pipChange"), change);
    details.insert(QStringLiteral("activeSources"), m_ctx.sources->activeCount());
    details.insert(QStringLiteral("pipUrl"), url.toString());
    details.insert(QStringLiteral("pipFramesBefore"), framesBefore);
    details.insert(QStringLiteral("pipSinks"), m_ctx.sources->sinksOf(url));
    details.insert(QStringLiteral("pipError"), m_ctx.sources->errorOf(url));
    QQuickItem *pipLayer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("pipLayer"));
    details.insert(QStringLiteral("pipLayerUrl"), pipLayer ? pipLayer->property("videoUrl").toUrl().toString() : QStringLiteral("(absente)"));
    details.insert(QStringLiteral("pipLayerShown"), pipLayer && pipLayer->property("shown").toBool());
    details.insert(QStringLiteral("frames"), stats.toJson());

    details.insert(QStringLiteral("baseVideoFrames"), m_ctx.media->framesDelivered());

    // Son de l'incrustation (la mire H.264 a une piste AAC) : muet par défaut ; activé, il sort, à l'antenne seulement ;
    // en répétition il se tait ; coupé, il se tait.
    const bool mutedByDefault = !m_ctx.live->pipAudio() && !m_ctx.sources->isAudible(url) && m_ctx.sources->audibleSource().isEmpty();
    waitUntil([&] { return m_ctx.sources->audioOf(url) >= 0; }, 3000);
    const int pipHasAudio = m_ctx.sources->audioOf(url);
    m_ctx.live->setPipAudio(true);
    pump(300);
    const bool audibleOnAir = m_ctx.sources->isAudible(url);
    m_ctx.live->setRehearsal(true);
    pump(200);
    const bool silentInRehearsal = !m_ctx.sources->isAudible(url) && !m_ctx.live->pipAudioHold().isEmpty();
    m_ctx.live->setRehearsal(false);
    pump(200);
    const bool audibleAgain = m_ctx.sources->isAudible(url);
    m_ctx.live->setPipAudio(false);
    pump(200);
    const bool mutedAgain = !m_ctx.sources->isAudible(url) && m_ctx.sources->audibleSource().isEmpty();
    details.insert(QStringLiteral("pipAudio"), QJsonObject { { QStringLiteral("mutedByDefault"), mutedByDefault },
                                                             { QStringLiteral("hasAudioTrack"), pipHasAudio },
                                                             { QStringLiteral("audibleOnAir"), audibleOnAir },
                                                             { QStringLiteral("silentInRehearsal"), silentInRehearsal },
                                                             { QStringLiteral("audibleAgain"), audibleAgain },
                                                             { QStringLiteral("mutedAgain"), mutedAgain } });
    const bool audioOk = mutedByDefault && pipHasAudio == 1 && audibleOnAir && silentInRehearsal && audibleAgain && mutedAgain;
    m_ctx.live->hidePip();
    m_ctx.live->setPipRect(0.64, 0.06, 0.3, 0.3);
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    const auto &items = m_ctx.document->service().items;
    for (int i = 0; i < items.size(); ++i) {
        if (!addedId.isEmpty() && items.at(i).id == addedId) {
            m_ctx.studio->removeItem(i);
            break;
        }
    }
    pump(300);
    // L'incrustation défile : sur la mire, seuls un trait et le minutage bougent (2,7 mesuré) ; une image figée donne 0.
    record(name, shownImage && redShare > 0.3 && whiteShare > 0.003 && shownVideo && framesAfter - framesBefore > 30 && change > 1
                     && stats.fps >= 45 && audioOk, details);
}

// --- Caméras (R6) : seulement avec une vraie caméra et l'accord déjà donné à macOS ------------------------------

void SelfTest::stepCamera()
{
    const QString name = QStringLiteral("Caméra réelle sur la vraie sortie : en incrustation puis en base, ses images arrivent ; en base "
                                        "elle remplace la diapositive et un bandeau reste par-dessus");
    QQuickWindow *output = audienceWindow();
    const int song = itemIndexOfKind(QStringLiteral("song"));
    if (!output || !m_ctx.sources || song < 0) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de chant dans le service d'essai"));
        return;
    }
    const QList<CameraDirectory::Camera> cameras = m_ctx.sources->availableCameras();
    const QString permission = m_ctx.sources->cameraPermission();
    if (cameras.isEmpty()) {
        skip(name, QStringLiteral("aucune caméra proposée par ce poste"));
        return;
    }
    if (permission != QLatin1String("granted")) {
        // L'autotest ne demande jamais l'accès : c'est à la personne de le donner (« Autoriser les caméras »).
        skip(name, QStringLiteral("%1 caméra(s) proposée(s), mais accès %2 — l'autotest ne le demande jamais "
                                  "(« Autoriser les caméras », espace Régie)")
                       .arg(cameras.size())
                       .arg(permission == QLatin1String("denied") ? QStringLiteral("refusé") : QStringLiteral("pas encore autorisé")));
        return;
    }
    QJsonObject details;
    const QString id = cameras.constFirst().id;
    const QUrl source(CameraDirectory::sourceOf(id));
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    m_ctx.live->goTo(song, 0);
    const bool pip = m_ctx.live->showPipCamera(id);
    waitUntil([&] { return m_ctx.sources->framesOf(source) > 10; }, 6000);
    const int pipFrames = m_ctx.sources->framesOf(source);
    capture(output, QStringLiteral("r6-camera-incrustation.png"), &details);
    m_ctx.live->hidePip();
    const bool based = m_ctx.live->showCameraBase(id);
    m_ctx.live->showBand(song, 0);
    pump(1500);
    QQuickItem *baseLayer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("baseSourceLayer"));
    const bool baseShown = baseLayer && baseLayer->property("shown").toBool();
    const int baseFrames = m_ctx.sources->framesOf(source);
    capture(output, QStringLiteral("r6-camera-en-base.png"), &details);
    details.insert(QStringLiteral("cameras"), int(cameras.size()));
    details.insert(QStringLiteral("pip"), pip);
    details.insert(QStringLiteral("pipFrames"), pipFrames);
    details.insert(QStringLiteral("based"), based);
    details.insert(QStringLiteral("baseShown"), baseShown);
    details.insert(QStringLiteral("baseFrames"), baseFrames);
    details.insert(QStringLiteral("error"), m_ctx.sources->errorOf(source));
    m_ctx.live->hideBand();
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));   // une diapositive remplace la caméra
    pump(300);
    record(name, pip && pipFrames > 10 && based && baseShown && m_ctx.live->cameraBaseMap().isEmpty(), details);
}

// --- Téléphone en SRT (R7), simulé sur ce poste : reçu, coupé, repris, sur la vraie sortie -----------------------

void SelfTest::stepPhone()
{
    const QString name = QStringLiteral("Téléphone en SRT sur la vraie sortie (simulé sur ce poste : ffmpeg du système et relais "
                                        "srt-live-transmit) : reçu en incrustation, coupé (image figée puis retirée, fil principal "
                                        "sans à-coup), repris");
    QQuickWindow *output = audienceWindow();
    const int song = itemIndexOfKind(QStringLiteral("song"));
    const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
    const QString relayTool = QDir::homePath() + QStringLiteral("/Library/Caches/LyneStudio/media-deps/prefix/bin/srt-live-transmit");
    if (!output || !m_ctx.sources || song < 0) {
        skip(name, QStringLiteral("sortie de l'Assemblée fermée, ou pas de chant dans le service d'essai"));
        return;
    }
    if (!m_ctx.sources->srtAvailable() || ffmpeg.isEmpty() || !QFileInfo::exists(relayTool)) {
        skip(name, QStringLiteral("réception SRT absente de cette construction, ou rien pour simuler un téléphone (tools/build-media-deps.sh)"));
        return;
    }
    const auto freePort = [] {
        QUdpSocket probe;
        probe.bind(QHostAddress::LocalHost, 0);
        return int(probe.localPort());
    };
    const int port = freePort();
    const int udp = freePort();
    const QString passphrase = m_ctx.sources->generatePassphrase();
    const QVariantMap added = m_ctx.sources->addSrtSource(QStringLiteral("Téléphone d'essai"), port, 200, passphrase);
    const QString id = added.value(QStringLiteral("id")).toString();
    const QUrl source(QStringLiteral("srt:%1").arg(port));
    const auto state = [&] { return m_ctx.sources->stateOf(source).value(QStringLiteral("state")).toString(); };
    QProcess encoder;
    encoder.start(ffmpeg, { "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30",
                            "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-g", "30", "-pix_fmt", "yuv420p",
                            "-f", "mpegts", QStringLiteral("udp://127.0.0.1:%1?pkt_size=1316").arg(udp) });
    const auto startRelay = [&](QProcess &relay) {
        relay.start(relayTool, { QStringLiteral("udp://:%1").arg(udp),
                                 QStringLiteral("srt://127.0.0.1:%1?mode=caller&latency=200&pbkeylen=16&passphrase=%2").arg(port).arg(passphrase) });
    };
    QJsonObject details;
    QElapsedTimer timer;
    timer.start();
    QProcess relay;
    startRelay(relay);
    const bool received = added.value(QStringLiteral("ok")).toBool() && waitUntil([&] { return state() == QLatin1String("live"); }, 15000);
    details.insert(QStringLiteral("firstLiveMs"), double(timer.elapsed()));
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    m_ctx.live->goTo(song, 0);
    m_ctx.live->setPipRect(0.62, 0.06, 0.34, 0.34);
    const bool shown = received && m_ctx.live->showPipCamera(id);
    pump(500);
    const int framesBefore = m_ctx.sources->framesOf(source);
    pump(2000);
    const int framesIn2s = m_ctx.sources->framesOf(source) - framesBefore;
    capture(output, QStringLiteral("r7-telephone-incrustation.png"), &details);

    // Coupure franche : l'image reste figée, puis l'incrustation se retire ; le fil principal ne s'arrête pas.
    MainThreadWatchdog watchdog;
    watchdog.start();
    relay.kill();
    relay.waitForFinished(3000);
    timer.restart();
    QQuickItem *pipLayer = output->contentItem()->findChild<QQuickItem *>(QStringLiteral("pipLayer"));
    const bool hidden = waitUntil([&] { return pipLayer && !pipLayer->property("sourceShown").toBool(); }, 6000);
    details.insert(QStringLiteral("hiddenAfterMs"), double(timer.elapsed()));
    // Le téléphone revient.
    QProcess again;
    startRelay(again);
    timer.restart();
    const bool recovered = waitUntil([&] { return state() == QLatin1String("live"); }, 20000)
                           && waitUntil([&] { return pipLayer && pipLayer->property("sourceShown").toBool(); }, 3000);
    details.insert(QStringLiteral("recoveredMs"), double(timer.elapsed()));
    watchdog.stop();
    capture(output, QStringLiteral("r7-telephone-repris.png"), &details);
    const MainThreadWatchdog::Stats stalls = watchdog.stats();
    details.insert(QStringLiteral("received"), received);
    details.insert(QStringLiteral("shown"), shown);
    details.insert(QStringLiteral("framesIn2s"), framesIn2s);
    details.insert(QStringLiteral("hidden"), hidden);
    details.insert(QStringLiteral("recovered"), recovered);
    details.insert(QStringLiteral("mainThread"), stalls.toJson());
    for (const QVariant &network : m_ctx.sources->networkSources()) {
        if (network.toMap().value(QStringLiteral("id")) == id)
            details.insert(QStringLiteral("decoder"), network.toMap().value(QStringLiteral("decoder")).toString());
    }

    m_ctx.live->hidePip();
    m_ctx.live->setPipRect(0.64, 0.06, 0.3, 0.3);
    again.kill();
    again.waitForFinished(3000);
    encoder.kill();
    encoder.waitForFinished(3000);
    m_ctx.sources->removeNetworkSource(id);
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    pump(300);
    record(name, received && shown && framesIn2s > 40 && hidden && recovered && stalls.maxMs < 100, details);
}

// --- Cadre de sortie : l'image réelle de la sortie, et ce qu'elle coûte au direct ----------------------------

void SelfTest::stepOutputFrame()
{
    const QString name = QStringLiteral("Cadre de sortie : image réelle identique à la sortie, qui la suit, sans ralentir la vidéo");
    QJsonObject details;
    OutputTap *tap = m_ctx.audienceOutput->tap();
    if (!waitUntil([this] { return m_ctx.audienceOutput->isShowing(); }, 5000) || !audienceWindow()) {
        skip(name, QStringLiteral("la sortie Assemblée n'est pas ouverte"));
        return;
    }
    const auto latest = [&](int after) {
        return waitUntil([&] { return tap->frameSerial() > after; }, 4000);
    };
    // Le cadre et la sortie, au même instant : l'écart doit être nul à l'œil.
    const auto compare = [&](const QString &key, const QString &file) {
        pump(350);
        QJsonObject scratch;
        const QImage onOutput = capture(audienceWindow(), {}, &scratch);
        const QImage shown = tap->frame();
        if (!file.isEmpty())
            shown.save(QDir(m_options.outputDir).filePath(file));
        const double gap = difference(shown, onOutput);
        details.insert(key, gap);
        return gap;
    };

    const bool watching = tap->isWatching();
    details.insert(QStringLiteral("watchingWhileFrameVisible"), watching);
    const int song = itemIndexOfKind(QStringLiteral("song"));
    int serial = tap->frameSerial();
    m_ctx.live->goTo(song, 1);
    const bool first = latest(serial);
    const QImage before = tap->frame();
    const double gapFirst = compare(QStringLiteral("frameVsOutput"), QStringLiteral("14-cadre-image-reelle.png"));
    serial = tap->frameSerial();
    m_ctx.live->next();
    const bool second = latest(serial);
    const double gapSecond = compare(QStringLiteral("frameVsOutputAfterNext"), {});
    const double moved = difference(before, tap->frame());
    details.insert(QStringLiteral("frameChangeOnNext"), moved);
    details.insert(QStringLiteral("frameSize"), QStringLiteral("%1x%2 (sortie %3x%4)").arg(tap->frame().width()).arg(tap->frame().height())
                                                   .arg(tap->sourceSize().width()).arg(tap->sourceSize().height()));

    // Coût pendant une vidéo : images rendues par la sortie avec et sans prise d'image.
    struct Pace {
        std::mutex lock;
        QElapsedTimer clock;
        qint64 last = -1;
        qint64 longest = 0;
        int frames = 0;
    };
    const auto measure = [&](int ms) {
        auto pace = std::make_shared<Pace>();
        pace->clock.start();
        const auto connection = connect(audienceWindow(), &QQuickWindow::frameSwapped, this, [pace] {
            std::lock_guard guard(pace->lock);
            const qint64 now = pace->clock.elapsed();
            if (pace->last >= 0)
                pace->longest = qMax(pace->longest, now - pace->last);
            pace->last = now;
            ++pace->frames;
        }, Qt::DirectConnection);
        const qint64 videoBefore = m_ctx.media->framesDelivered();
        pump(ms);
        disconnect(connection);
        std::lock_guard guard(pace->lock);
        return QJsonObject {
            { QStringLiteral("outputFps"), qRound(pace->frames * 10000.0 / ms) / 10.0 },
            { QStringLiteral("longestFrameGapMs"), pace->longest },
            { QStringLiteral("videoFrames"), m_ctx.media->framesDelivered() - videoBefore },
        };
    };
    const int video = itemIndexOfKind(QStringLiteral("media"), 1);
    m_ctx.live->goToItem(video);
    const bool playing = waitUntil([this] { return m_ctx.media->framesDelivered() >= 10 && m_ctx.media->isPlaying(); }, 8000);
    // La boucle se règle une fois le média chargé (le chargement applique le réglage de l'élément) : la vidéo
    // doit tourner pendant toute la mesure, sinon la comparaison ne vaut rien.
    m_ctx.media->setLooping(true);
    pump(500);
    // Sans, avec, puis sans de nouveau : l'ordre ne peut pas avantager l'un des deux.
    tap->setSuspended(true);
    pump(300);
    const QJsonObject withoutA = measure(2500);
    tap->setSuspended(false);
    pump(300);
    const QJsonObject with = measure(2500);
    const qreal captureRate = tap->captureRate();
    tap->setSuspended(true);
    pump(300);
    const QJsonObject withoutB = measure(2500);
    tap->setSuspended(false);
    m_ctx.media->stop();
    m_ctx.media->setLooping(false);
    details.insert(QStringLiteral("withoutFrameCapture"), QJsonArray { withoutA, withoutB });
    details.insert(QStringLiteral("withFrameCapture"), with);
    details.insert(QStringLiteral("capturesPerSecond"), qRound(captureRate * 10) / 10.0);

    // La mesure n'est valable que si la vidéo a tourné sans s'arrêter dans les trois fenêtres (≈ 30 i/s).
    const auto videoRan = [](const QJsonObject &m) { return m.value(QStringLiteral("videoFrames")).toInt() >= 50; };
    const bool valid = playing && videoRan(withoutA) && videoRan(with) && videoRan(withoutB);
    details.insert(QStringLiteral("measurementValid"), valid);
    const double fpsWith = with.value(QStringLiteral("outputFps")).toDouble();
    const double fpsWithout = qMin(withoutA.value(QStringLiteral("outputFps")).toDouble(), withoutB.value(QStringLiteral("outputFps")).toDouble());
    const bool cheap = valid && fpsWithout > 0 && fpsWith >= 0.9 * fpsWithout && fpsWith >= 20
        && with.value(QStringLiteral("videoFrames")).toInt() >= 0.9 * qMin(withoutA.value(QStringLiteral("videoFrames")).toInt(),
                                                                         withoutB.value(QStringLiteral("videoFrames")).toInt())
        && captureRate >= 5;
    details.insert(QStringLiteral("videoUnaffected"), cheap);
    record(name, watching && first && second && gapFirst < 2.0 && gapSecond < 2.0 && moved > kDifferentImage && cheap, details);
}

// --- P1 : l'aperçu de l'éditeur est fidèle à la sortie réelle -------------------------------------------------
// Une diapositive composée (fond dégradé assombri, forme, image, texte avec contour et fond de lisibilité,
// texte animé) est envoyée en direct ; la vignette de l'éditeur et l'image relue sur la sortie sont comparées,
// une fois l'animation terminée.
void SelfTest::stepEditorMatchesOutput()
{
    const QString name = QStringLiteral("Éditeur : l'aperçu d'une diapositive composée correspond à l'image réelle de la sortie");
    QJsonObject details;
    OutputTap *tap = m_ctx.audienceOutput->tap();
    if (!m_ctx.audienceOutput->isShowing() || !audienceWindow()) {
        skip(name, QStringLiteral("la sortie Assemblée n'est pas ouverte"));
        return;
    }
    const int savedItem = m_ctx.live->liveItem();
    const int savedSlide = m_ctx.live->liveSlide();
    StudioController *studio = m_ctx.studio;

    const int item = studio->addFreeItem(QStringLiteral("Composition d'essai"));
    bool built = item >= 0;
    built = built && studio->setSlideBackground(item, 0, { { QStringLiteral("type"), QStringLiteral("gradient") },
                                                           { QStringLiteral("from"), QStringLiteral("#1e4a7a") },
                                                           { QStringLiteral("to"), QStringLiteral("#0a0f1a") },
                                                           { QStringLiteral("dim"), 0.2 } });
    const QString shape = studio->addObject(item, 0, QStringLiteral("shape"));
    built = built && !shape.isEmpty()
        && studio->updateObject(item, 0, shape, { { QStringLiteral("x"), 0.05 }, { QStringLiteral("y"), 0.72 }, { QStringLiteral("w"), 0.9 },
                                                  { QStringLiteral("h"), 0.2 }, { QStringLiteral("color"), QStringLiteral("#c2410c") },
                                                  { QStringLiteral("opacity"), 0.85 }, { QStringLiteral("radius"), 24 } });
    const QString image = studio->addObject(item, 0, QStringLiteral("image"), m_imageId);
    built = built && !image.isEmpty()
        && studio->updateObject(item, 0, image, { { QStringLiteral("x"), 0.62 }, { QStringLiteral("y"), 0.08 }, { QStringLiteral("w"), 0.32 },
                                                  { QStringLiteral("h"), 0.32 } });
    const QString text = studio->addObject(item, 0, QStringLiteral("text"));
    built = built && !text.isEmpty()
        && studio->updateObject(item, 0, text, { { QStringLiteral("text"), QStringLiteral("Bienvenue à tous") }, { QStringLiteral("x"), 0.06 },
                                                 { QStringLiteral("y"), 0.12 }, { QStringLiteral("w"), 0.52 }, { QStringLiteral("h"), 0.3 },
                                                 { QStringLiteral("size"), 110 }, { QStringLiteral("color"), QStringLiteral("#fff7e6") },
                                                 { QStringLiteral("outline"), QVariantMap { { QStringLiteral("width"), 3 }, { QStringLiteral("color"), QStringLiteral("#000000") } } },
                                                 { QStringLiteral("scrim"), QVariantMap { { QStringLiteral("opacity"), 0.45 }, { QStringLiteral("padding"), 24 } } } });
    const QString caption = studio->addObject(item, 0, QStringLiteral("text"));
    built = built && !caption.isEmpty()
        && studio->updateObject(item, 0, caption, { { QStringLiteral("text"), QStringLiteral("Culte d'essai — texte animé") }, { QStringLiteral("x"), 0.08 },
                                                    { QStringLiteral("y"), 0.74 }, { QStringLiteral("w"), 0.84 }, { QStringLiteral("h"), 0.16 },
                                                    { QStringLiteral("size"), 64 },
                                                    { QStringLiteral("motion"), QVariantMap { { QStringLiteral("in"), QStringLiteral("rise") },
                                                                                              { QStringLiteral("durationMs"), 700 } } } });
    details.insert(QStringLiteral("built"), built);

    // L'aperçu de l'éditeur : la vignette de la diapositive, telle que l'éditeur la dessine (arbre visuel).
    const std::function<QQuickItem *(QQuickItem *)> thumbnailIn = [&](QQuickItem *root) -> QQuickItem * {
        for (QQuickItem *child : root->childItems()) {
            if (child->objectName() == QLatin1String("slideThumbView") && child->isVisible() && child->width() > 40)
                return child;
            if (QQuickItem *found = thumbnailIn(child))
                return found;
        }
        return nullptr;
    };
    const auto grabThumbnail = [&] {
        QImage image;
        QQuickItem *thumb = thumbnailIn(m_ctx.mainWindow->contentItem());
        details.insert(QStringLiteral("thumbnailFound"), thumb != nullptr);
        if (!thumb)
            return image;
        // La vignette n'est pas tout à fait au 16:9 : la diapositive y est centrée, avec de fines bandes noires.
        // On ne garde que la diapositive, comme sur la sortie.
        const double scale = qMin(thumb->width() / 1920.0, thumb->height() / 1080.0);
        const QRectF slideRect((thumb->width() - 1920.0 * scale) / 2, (thumb->height() - 1080.0 * scale) / 2, 1920.0 * scale, 1080.0 * scale);
        const QSize full(qRound(thumb->width() * 4), qRound(thumb->height() * 4));
        const QSharedPointer<QQuickItemGrabResult> grab = thumb->grabToImage(full);
        bool ready = false;
        if (grab) {
            connect(grab.data(), &QQuickItemGrabResult::ready, this, [&ready] { ready = true; });
            waitUntil([&] { return ready; }, 4000);
            const QImage whole = grab->image();
            const double fx = whole.width() / thumb->width();
            const double fy = whole.height() / thumb->height();
            image = whole.copy(QRect(qRound(slideRect.x() * fx), qRound(slideRect.y() * fy),
                                     qRound(slideRect.width() * fx), qRound(slideRect.height() * fy)));
            details.insert(QStringLiteral("thumbnailSize"), QStringLiteral("%1x%2").arg(thumb->width()).arg(thumb->height()));
        }
        return image;
    };
    m_ctx.live->selectItem(item);
    m_ctx.live->selectSlide(item, 0);
    pump(500);
    const QImage preview = grabThumbnail();
    if (!preview.isNull())
        preview.save(QDir(m_options.outputDir).filePath(QStringLiteral("15-editeur-apercu.png")));

    // À l'antenne : on attend la fin de l'animation, puis l'image relue sur la sortie.
    const int serial = tap->frameSerial();
    const bool sent = m_ctx.live->sendSelectionLive() && m_ctx.live->liveItem() == item;
    pump(1600);
    waitUntil([&] { return tap->frameSerial() > serial; }, 3000);
    pump(500);
    const QImage onOutput = tap->frame();
    if (!onOutput.isNull())
        onOutput.save(QDir(m_options.outputDir).filePath(QStringLiteral("15-sortie-reelle.png")));
    QJsonObject scratch;
    const QImage grabbed = capture(audienceWindow(), {}, &scratch);
    const double gap = difference(preview, onOutput);
    details.insert(QStringLiteral("editorVsOutput"), gap);
    details.insert(QStringLiteral("frameVsOutputWindow"), difference(onOutput, grabbed));
    details.insert(QStringLiteral("previewCaptured"), !preview.isNull());
    // Contre-épreuve : la même comparaison avec une autre diapositive doit, elle, montrer un écart net.
    const int other = itemIndexOfKind(QStringLiteral("song"));
    m_ctx.live->selectItem(other);
    m_ctx.live->selectSlide(other, 0);
    pump(400);
    const QImage otherPreview = grabThumbnail();
    const double control = difference(otherPreview, onOutput);
    details.insert(QStringLiteral("otherSlideVsOutput"), control);

    // L'essai rend la régie comme il l'a trouvée.
    studio->removeItem(item);
    if (savedItem >= 0)
        m_ctx.live->goTo(savedItem, savedSlide);
    pump(300);

    record(name, built && sent && !preview.isNull() && !onOutput.isNull() && gap < 3.0 && control > 2.0 * qMax(gap, 1.0), details);
}

// --- P2 : médias à l'antenne — rien de figé, et un cadrage fidèle à l'éditeur ---------------------------------
// Tout est jugé sur l'image réellement relue sur la sortie (OutputTap) : une vidéo qui joue change d'une image
// à l'autre ; changer de média, finir un clip, relire, enchaîner ne laissent pas l'ancienne image à l'écran.
void SelfTest::stepMediaOnOutput()
{
    const QString name = QStringLiteral("Médias à l'antenne : rien de figé (lecture, changement, fin au noir, relecture, enchaînement), cadrage fidèle");
    QJsonObject details;
    OutputTap *tap = m_ctx.audienceOutput->tap();
    if (!m_ctx.audienceOutput->isShowing() || !audienceWindow()) {
        skip(name, QStringLiteral("la sortie Assemblée n'est pas ouverte"));
        return;
    }
    const int savedItem = m_ctx.live->liveItem();
    const int savedSlide = m_ctx.live->liveSlide();
    StudioController *studio = m_ctx.studio;
    MediaEngine *media = m_ctx.media;

    QString hevcId, message;
    const bool imported = importMedia(sample(QStringLiteral("media/lyne-mire-hevc-aac.mp4")), false, &hevcId, &message);
    const int a = studio->addMedia(m_videoId);
    const int b = imported ? studio->addMedia(hevcId) : -1;
    details.insert(QStringLiteral("prepared"), imported && a >= 0 && b >= 0);

    // Deux images relues à 700 ms d'écart : différentes si la vidéo joue vraiment à l'écran.
    const auto frameAfter = [&](int serial) {
        waitUntil([&] { return tap->frameSerial() > serial; }, 3000);
        return tap->frame();
    };
    const auto moving = [&](const QString &key) {
        const QImage first = frameAfter(tap->frameSerial());
        pump(700);
        const QImage second = frameAfter(tap->frameSerial());
        const double gap = difference(first, second);
        details.insert(key, gap);
        return gap > 0.8;
    };

    // 1. Lecture.
    m_ctx.live->goTo(a, 0);
    const bool playingA = waitUntil([&] { return media->isPlaying(); }, 8000);
    const bool movesA = playingA && moving(QStringLiteral("movingFirstVideo"));
    const QImage lastOfA = tap->frame();
    // 2. Changer de média en pleine lecture.
    m_ctx.live->goTo(b, 0);
    const bool playingB = waitUntil([&] { return media->isPlaying() && media->source().toLocalFile().endsWith(QLatin1String("hevc-aac.mp4")); }, 8000);
    pump(500);
    const double switchGap = difference(lastOfA, frameAfter(tap->frameSerial()));
    details.insert(QStringLiteral("changeAfterSwitch"), switchGap);
    const bool movesB = playingB && moving(QStringLiteral("movingSecondVideo"));
    // 3. Fin du clip : un élément média finit au noir.
    media->seek(media->duration() - 400);
    const bool ended = waitUntil([&] { return m_ctx.live->isMediaEnded(); }, 6000);
    pump(400);
    const QImage atEnd = frameAfter(tap->frameSerial());
    details.insert(QStringLiteral("brightestAtEnd"), brightest(atEnd));
    const bool blackAtEnd = ended && brightest(atEnd) <= kBlackThreshold;
    // 4. Relire.
    const bool replayed = media->play() && waitUntil([&] { return !m_ctx.live->isMediaEnded() && media->isPlaying(); }, 4000);
    const bool movesAgain = replayed && moving(QStringLiteral("movingAfterReplay"));
    // 5. Enchaîner : le premier passe au suivant à sa fin.
    studio->setBackgroundOption(a, 0, QStringLiteral("endAction"), QStringLiteral("next"));
    m_ctx.live->goTo(a, 0);
    waitUntil([&] { return media->isPlaying(); }, 8000);
    media->seek(media->duration() - 400);
    const bool chained = waitUntil([&] { return m_ctx.live->liveItem() == b && media->isPlaying(); }, 8000);
    const bool movesChained = chained && moving(QStringLiteral("movingAfterChain"));
    media->stop();

    // 6. Cadrage : une image agrandie et décalée, telle que l'éditeur la montre, telle que la sortie l'affiche.
    const int image = studio->addMedia(m_imageId);
    m_ctx.live->goTo(image, 0);
    pump(600);
    const QImage plain = frameAfter(tap->frameSerial());
    studio->setBackgroundOption(image, 0, QStringLiteral("zoom"), 1.8);
    studio->setBackgroundOption(image, 0, QStringLiteral("focusX"), 0.0);
    studio->setBackgroundOption(image, 0, QStringLiteral("fit"), QStringLiteral("blur"));
    const int serial = tap->frameSerial();
    m_ctx.live->applyProgramEdits();
    pump(600);
    const QImage zoomed = frameAfter(serial);
    zoomed.save(QDir(m_options.outputDir).filePath(QStringLiteral("16-sortie-cadrage.png")));
    details.insert(QStringLiteral("zoomChangesOutput"), difference(plain, zoomed));
    // L'éditeur : la vignette de la diapositive, sans les bandes de la vignette.
    m_ctx.live->selectItem(image);
    m_ctx.live->selectSlide(image, 0);
    pump(500);
    QImage preview;
    {
        const std::function<QQuickItem *(QQuickItem *)> find = [&](QQuickItem *root) -> QQuickItem * {
            for (QQuickItem *child : root->childItems()) {
                if (child->objectName() == QLatin1String("slideThumbView") && child->isVisible() && child->width() > 40)
                    return child;
                if (QQuickItem *found = find(child))
                    return found;
            }
            return nullptr;
        };
        if (QQuickItem *thumb = find(m_ctx.mainWindow->contentItem())) {
            const double scale = qMin(thumb->width() / 1920.0, thumb->height() / 1080.0);
            const QRectF slideRect((thumb->width() - 1920.0 * scale) / 2, (thumb->height() - 1080.0 * scale) / 2, 1920.0 * scale, 1080.0 * scale);
            const QSharedPointer<QQuickItemGrabResult> grab = thumb->grabToImage(QSize(qRound(thumb->width() * 4), qRound(thumb->height() * 4)));
            bool ready = false;
            if (grab) {
                connect(grab.data(), &QQuickItemGrabResult::ready, this, [&ready] { ready = true; });
                waitUntil([&] { return ready; }, 4000);
                const QImage whole = grab->image();
                const double fx = whole.width() / thumb->width();
                const double fy = whole.height() / thumb->height();
                preview = whole.copy(QRect(qRound(slideRect.x() * fx), qRound(slideRect.y() * fy),
                                           qRound(slideRect.width() * fx), qRound(slideRect.height() * fy)));
            }
        }
    }
    const double framingGap = difference(preview, zoomed);
    details.insert(QStringLiteral("editorVsOutputFraming"), framingGap);

    // L'essai rend la régie comme il l'a trouvée.
    for (int index : { image, b, a }) {
        if (index >= 0)
            studio->removeItem(index);
    }
    if (savedItem >= 0)
        m_ctx.live->goTo(savedItem, savedSlide);
    pump(300);

    record(name, imported && movesA && switchGap > 2.0 && movesB && blackAtEnd && movesAgain && movesChained
                     && difference(plain, zoomed) > 2.0 && !preview.isNull() && framingGap < 3.0,
           details);
}

// --- Critère 10 : média manquant ----------------------------------------------------------------

// Un titre animé passe à l'antenne : son animation se joue sur la vraie sortie, image après image,
// et le garde-fou la mesure. Puis l'opérateur coupe les animations : le titre s'affiche d'un coup.
void SelfTest::stepAnimatedTitle()
{
    const QString name = QStringLiteral("Titre animé : joué sur la sortie, mesuré, puis affiché immobile sur demande");
    QJsonObject details;
    QQuickWindow *output = audienceWindow();
    if (!output || !m_ctx.motion) {
        skip(name, QStringLiteral("aucune sortie Assemblée ouverte"));
        return;
    }
    // La couche de la sortie qui joue les mouvements.
    const auto layer = [&]() -> QObject * {
        for (QObject *child : output->findChildren<QObject *>()) {
            if (child->property("reportsFrames").toBool() && child->property("motionMs").isValid())
                return child;
        }
        return nullptr;
    };

    // L'essai rend la régie comme il l'a trouvée : sélection, antenne et déroulé.
    const int selectedBefore = m_ctx.live->selectedItem();
    const int liveItemBefore = m_ctx.live->liveItem();
    const int liveSlideBefore = m_ctx.live->liveSlide();
    const int count = int(m_ctx.document->service().items.size());
    m_ctx.live->selectItem(count - 1);
    const int index = m_ctx.studio->addTitle(QStringLiteral("announcement"),
                                            { { QStringLiteral("title"), QStringLiteral("Repas partagé") },
                                              { QStringLiteral("body"), QStringLiteral("Dimanche prochain à midi") } });
    bool ok = index >= 0 && m_ctx.motion->isActive();
    QJsonObject scratch;
    const QImage before = capture(output, {}, &scratch);
    ok = ok && m_ctx.live->goToItem(index);

    // Pendant l'animation : l'horloge avance, le garde-fou reçoit les images de la sortie.
    QObject *playing = layer();
    const int total = playing ? playing->property("motionMs").toInt() : 0;
    details.insert(QStringLiteral("motionMs"), total);
    bool sawMiddle = false;
    bool measured = false;
    waitUntil([&] {
        const double clock = playing ? playing->property("motionClock").toDouble() : -1;
        sawMiddle = sawMiddle || (clock > 0 && clock < total);
        measured = measured || m_ctx.motion->isAnimating();
        return clock >= total && total > 0;
    }, 6000);
    details.insert(QStringLiteral("animationPlayedOnTheOutput"), sawMiddle);
    details.insert(QStringLiteral("framesMeasuredDuringIt"), measured);
    details.insert(QStringLiteral("stillActiveAfterwards"), m_ctx.motion->isActive());
    pump(200);
    const QImage shown = capture(output, QStringLiteral("12b-sortie-titre-anime.png"), &details);
    ok = ok && total > 0 && sawMiddle && measured && !m_ctx.motion->isAnimating() && m_ctx.motion->isActive()
        && difference(before, shown) >= kDifferentImage;

    // Animations coupées par l'opérateur : le même titre, renvoyé, est en place sans rien jouer.
    m_ctx.motion->setEnabled(false);
    m_ctx.live->goToItem(index - 1 >= 0 ? index - 1 : index);
    m_ctx.live->goToItem(index);
    pump(300);
    QObject *still = layer();
    const bool noClock = still && still->property("motionClock").toDouble() < 0;
    const QImage immobile = capture(output, {}, &scratch);
    details.insert(QStringLiteral("staticWhenTurnedOff"), noClock);
    details.insert(QStringLiteral("sameFinalPicture"), difference(shown, immobile));
    ok = ok && noClock && difference(shown, immobile) <= kSameImage;
    m_ctx.motion->setEnabled(true);

    // Le titre d'essai est retiré : la suite du scénario retrouve le déroulé, l'antenne et la sélection.
    ok = ok && m_ctx.studio->removeItem(index) && m_ctx.document->service().items.size() == count;
    if (liveItemBefore >= 0)
        m_ctx.live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
    m_ctx.live->selectItem(selectedBefore);
    details.insert(QStringLiteral("stateRestored"), m_ctx.live->selectedItem() == selectedBefore && m_ctx.live->liveItem() == liveItemBefore);
    ok = ok && m_ctx.live->selectedItem() == selectedBefore && m_ctx.live->liveItem() == liveItemBefore;
    record(name, ok, details);
}

void SelfTest::stepMissingMedia()
{
    QJsonObject details;
    const QString working = QDir(m_options.outputDir).filePath(QStringLiteral("a-supprimer.png"));
    QFile::remove(working);
    bool ok = QFile::copy(sample(QStringLiteral("media/lyne-mire.png")), working);

    QString mediaId, message;
    ok = ok && importMedia(working, false, &mediaId, &message);
    const int item = m_ctx.studio->addMedia(mediaId);
    ok = ok && item >= 0;

    // Le fichier disparaît du disque pendant la préparation.
    ok = ok && QFile::remove(working);
    const bool wentLive = m_ctx.live->goToItem(item);
    pump(400);
    const QStringList warnings = m_ctx.live->programWarnings();
    const QString rowWarning = m_ctx.live->rundown()->get(item).value(QStringLiteral("warning")).toString();
    capture(m_ctx.mainWindow, QStringLiteral("14-regie-media-manquant.png"), &details);
    const bool stillRunning = m_ctx.live->next() || m_ctx.live->previous();

    // Relier le média à un nouvel emplacement.
    bool relinked = false;
    bool done = false;
    const auto connection = connect(m_ctx.studio->importer(), &MediaImporter::finished, this, [&](bool success, const QString &, const QString &) {
        done = true;
        relinked = success;
    });
    m_ctx.studio->importer()->relink(mediaId, QUrl::fromLocalFile(sample(QStringLiteral("media/lyne-mire.png"))));
    waitUntil([&] { return done; }, 10000);
    disconnect(connection);
    m_ctx.live->goToItem(item);
    pump(300);
    const bool healed = m_ctx.live->programWarnings().isEmpty();

    details.insert(QStringLiteral("wentLiveAnyway"), wentLive);
    details.insert(QStringLiteral("programWarnings"), QJsonArray::fromStringList(warnings));
    details.insert(QStringLiteral("rundownWarning"), rowWarning);
    details.insert(QStringLiteral("relinked"), relinked);
    details.insert(QStringLiteral("warningGoneAfterRelink"), healed);

    record(QStringLiteral("Média manquant signalé clairement, application intacte, puis média relié"),
           ok && wentLive && !warnings.isEmpty() && !rowWarning.isEmpty() && stillRunning && relinked && healed, details);
}

// --- Critère 17 : codec non pris en charge --------------------------------------------------------

void SelfTest::stepUnsupportedMedia()
{
    QJsonObject details;
    const QString source = sample(QStringLiteral("media/lyne-mire-vp9-opus.webm"));
    const QByteArray hashBefore = fileHash(source);
    const int countBefore = int(m_ctx.library->media().size());

    QString mediaId, message;
    const bool refused = !importMedia(source, false, &mediaId, &message);
    const bool nothingAdded = int(m_ctx.library->media().size()) == countBefore;
    const bool offered = !m_ctx.studio->importer()->convertibleSource().isEmpty();
    details.insert(QStringLiteral("refusalMessage"), message);
    details.insert(QStringLiteral("conversionOffered"), offered);
    details.insert(QStringLiteral("converterAvailable"), m_ctx.studio->importer()->isConverterAvailable());

    QString corruptId, corruptMessage;
    const bool corruptRefused = !importMedia(sample(QStringLiteral("media/lyne-corrompu.mp4")), false, &corruptId, &corruptMessage);
    details.insert(QStringLiteral("corruptRefused"), corruptRefused);

    bool converted = true;
    if (m_ctx.studio->importer()->isConverterAvailable()) {
        // Le fichier corrompu a remplacé la proposition : on redemande l'import du WebM.
        importMedia(source, false, &mediaId, &message);
        bool done = false;
        QString convertedId;
        const auto connection = connect(m_ctx.studio->importer(), &MediaImporter::finished, this,
                                        [&](bool success, const QString &text, const QString &id) {
                                            done = true;
                                            converted = success;
                                            convertedId = id;
                                            details.insert(QStringLiteral("conversionMessage"), text);
                                        });
        m_ctx.studio->importer()->convertAndImport(QStringLiteral("owned"));
        waitUntil([&] { return done; }, 90000);
        disconnect(connection);

        const MediaAsset asset = m_ctx.library->mediaAsset(convertedId);
        converted = done && converted && asset.kind == QLatin1String("video") && asset.managed && asset.exists()
            && asset.path.endsWith(QLatin1String(".mp4"));
        details.insert(QStringLiteral("convertedCodec"), asset.videoCodec);
        details.insert(QStringLiteral("convertedPath"), QFileInfo(asset.path).fileName());
    } else {
        skip(QStringLiteral("Conversion hors direct d'un média non pris en charge"),
             QStringLiteral("l'outil ffmpeg n'est pas installé sur ce poste"));
    }

    const bool originalIntact = !hashBefore.isEmpty() && fileHash(source) == hashBefore;
    details.insert(QStringLiteral("originalIntact"), originalIntact);

    record(QStringLiteral("Média non pris en charge : refusé avec motif, conversion proposée, original préservé"),
           refused && nothingAdded && offered && corruptRefused && converted && originalIntact, details);
}

// --- Mode répétition ----------------------------------------------------------------------------------

void SelfTest::stepRehearsal()
{
    QJsonObject details;
    const int song = itemIndexOfKind(QStringLiteral("song"));
    bool ok = m_ctx.live->goTo(song, 0);
    pump(350);
    QJsonObject scratch;
    const QImage program = capture(audienceWindow(), {}, &scratch);
    const QVariantMap programSlide = m_ctx.live->programSlide();

    m_ctx.live->setRehearsal(true);
    ok = ok && m_ctx.live->next() && m_ctx.live->next() && m_ctx.live->liveSlide() == 2;
    pump(400);
    const QImage during = capture(audienceWindow(), {}, &scratch);
    capture(m_ctx.mainWindow, QStringLiteral("15-regie-repetition.png"), &details);
    const bool outputUntouched = difference(program, during) < kSameImage && m_ctx.live->programSlide() == programSlide;
    const bool monitorFollows = m_ctx.live->currentSlide() != programSlide;

    m_ctx.live->setRehearsal(false);
    const bool backToProgram = m_ctx.live->liveItem() == song && m_ctx.live->liveSlide() == 0;

    details.insert(QStringLiteral("outputUntouched"), outputUntouched);
    details.insert(QStringLiteral("monitorFollowsRehearsal"), monitorFollows);
    details.insert(QStringLiteral("backToProgram"), backToProgram);
    record(QStringLiteral("Mode répétition : les diapositives s'enchaînent sans atteindre la sortie publique"),
           ok && outputUntouched && monitorFollows && backToProgram, details);
}

void SelfTest::stepUndo()
{
    const int count = int(m_ctx.document->service().items.size());
    const QJsonObject before = m_ctx.document->service().toJson();
    const int announcement = itemIndexOfKind(QStringLiteral("announcement"));

    const bool removed = m_ctx.studio->removeItem(announcement) && m_ctx.document->service().items.size() == count - 1;
    const bool moved = m_ctx.studio->moveItem(1, 3);
    const bool undone = m_ctx.studio->undo() && m_ctx.studio->undo();
    const bool identical = m_ctx.document->service().toJson() == before;
    const bool redone = m_ctx.studio->redo() && m_ctx.document->service().items.size() == count - 1;
    m_ctx.studio->undo();

    record(QStringLiteral("Suppression et déplacement dans le déroulé annulés puis rétablis"),
           removed && moved && undone && identical && redone && m_ctx.document->service().toJson() == before, {
               { QStringLiteral("removed"), removed },
               { QStringLiteral("restoredIdentical"), identical },
               { QStringLiteral("redone"), redone },
           });
}

void SelfTest::stepInspectorAndThemes()
{
    QJsonObject details;
    const int song = itemIndexOfKind(QStringLiteral("song"));
    m_ctx.live->selectSlide(song, 0);

    QVariantMap info = m_ctx.studio->slideInfo(song, 0);
    const QVariantMap object = info.value(QStringLiteral("objects")).toList().value(0).toMap();
    const QString objectId = object.value(QStringLiteral("id")).toString();
    const int themeSize = object.value(QStringLiteral("size")).toInt();

    // Régler un objet, puis le rendre au thème.
    bool ok = m_ctx.studio->updateObject(song, 0, objectId, { { QStringLiteral("size"), 50 }, { QStringLiteral("color"), QStringLiteral("#ffcc00") } });
    QVariantMap edited = m_ctx.studio->slideInfo(song, 0).value(QStringLiteral("objects")).toList().value(0).toMap();
    const bool overridden = edited.value(QStringLiteral("size")).toInt() == 50
        && edited.value(QStringLiteral("color")).toString() == QLatin1String("#ffcc00");
    ok = ok && m_ctx.studio->updateObject(song, 0, objectId, { { QStringLiteral("size"), QVariant() }, { QStringLiteral("color"), QVariant() } });
    edited = m_ctx.studio->slideInfo(song, 0).value(QStringLiteral("objects")).toList().value(0).toMap();
    const bool backToTheme = edited.value(QStringLiteral("size")).toInt() == themeSize;

    // Thème personnel appliqué à l'élément.
    const QString themeId = m_ctx.studio->duplicateTheme(m_ctx.library->defaultThemeId(), QStringLiteral("Thème d'essai"));
    ok = ok && !themeId.isEmpty()
        && m_ctx.studio->setThemeValue(themeId, QStringLiteral("text.body.color"), QStringLiteral("#33ddaa"))
        && m_ctx.studio->setItemField(song, QStringLiteral("themeId"), themeId);
    const QVariantMap themed = m_ctx.live->resolvedSlide(song, 0).value(QStringLiteral("objects")).toList().value(0).toMap();
    const bool themeApplied = themed.value(QStringLiteral("color")).toString() == QLatin1String("#33ddaa");

    showLibraryTab(8);   // Thèmes
    capture(m_ctx.mainWindow, QStringLiteral("16-regie-themes-inspecteur.png"), &details);

    // Fond média sur une diapositive de texte (image de la bibliothèque), puis retour au fond du thème.
    const QString imageId = m_ctx.document->service().items.at(itemIndexOfKind(QStringLiteral("media")))
                                .payload.value(QStringLiteral("mediaId")).toString();
    const bool backgroundSet = m_ctx.studio->setSlideBackground(
        song, 0, { { QStringLiteral("type"), QStringLiteral("media") }, { QStringLiteral("mediaId"), imageId } });
    const QVariantMap mediaBackground = m_ctx.live->resolvedSlide(song, 0).value(QStringLiteral("background")).toMap();
    const bool unknownRefused = !m_ctx.studio->setSlideBackground(
        song, 0, { { QStringLiteral("type"), QStringLiteral("media") }, { QStringLiteral("mediaId"), QStringLiteral("inconnu") } });
    pump(300);
    QJsonObject scratch;
    capture(m_ctx.mainWindow, QStringLiteral("16b-regie-fond-media.png"), &scratch);
    const bool backgroundBack = m_ctx.studio->setSlideBackground(song, 0, { { QStringLiteral("type"), QStringLiteral("theme") } })
        && m_ctx.live->resolvedSlide(song, 0).value(QStringLiteral("background")).toMap().value(QStringLiteral("kind")).toString()
            != QLatin1String("image");
    const bool mediaBackgroundOk = backgroundSet && unknownRefused && backgroundBack
        && mediaBackground.value(QStringLiteral("kind")).toString() == QLatin1String("image")
        && !mediaBackground.value(QStringLiteral("missing")).toBool();

    // Un thème fourni ne se modifie pas.
    const bool builtinProtected = !m_ctx.studio->setThemeValue(m_ctx.library->defaultThemeId(), QStringLiteral("text.body.color"),
                                                               QStringLiteral("#000000"));

    m_ctx.studio->setItemField(song, QStringLiteral("themeId"), QString());
    m_ctx.studio->deleteTheme(themeId);
    showLibraryTab(0);

    details.insert(QStringLiteral("objectOverride"), overridden);
    details.insert(QStringLiteral("backToTheme"), backToTheme);
    details.insert(QStringLiteral("customThemeApplied"), themeApplied);
    details.insert(QStringLiteral("builtinThemeProtected"), builtinProtected);
    details.insert(QStringLiteral("mediaBackground"), mediaBackgroundOk);
    record(QStringLiteral("Inspecteur et thèmes : réglage d'un objet, retour au thème, thème personnel, média en fond"),
           ok && overridden && backToTheme && themeApplied && builtinProtected && mediaBackgroundOk, details);
}

void SelfTest::stepShortcuts()
{
    if (!m_ctx.shortcuts)
        return;
    const QString original = m_ctx.shortcuts->sequence(QStringLiteral("black"));
    const bool duplicateRefused = !m_ctx.shortcuts->setSequence(QStringLiteral("safety"), original).isEmpty();
    const bool invalidRefused = !m_ctx.shortcuts->setSequence(QStringLiteral("safety"), QStringLiteral("pas une touche")).isEmpty();
    const bool changed = m_ctx.shortcuts->setSequence(QStringLiteral("safety"), QStringLiteral("F8")).isEmpty()
        && m_ctx.shortcuts->sequence(QStringLiteral("safety")) == QLatin1String("F8");
    const bool persisted = m_ctx.library->settingObject(QStringLiteral("shortcuts")).value(QStringLiteral("safety")).toString() == QLatin1String("F8");
    m_ctx.shortcuts->reset();
    const bool reset = m_ctx.shortcuts->sequence(QStringLiteral("safety")) == QLatin1String("F9");

    record(QStringLiteral("Raccourcis personnalisables : doublon refusé, changement enregistré, retour d'origine"),
           duplicateRefused && invalidRefused && changed && persisted && reset, {
               { QStringLiteral("duplicateRefused"), duplicateRefused },
               { QStringLiteral("invalidRefused"), invalidRefused },
               { QStringLiteral("persisted"), persisted },
           });
}

// --- Paquet .lyne-show : export puis import -----------------------------------------------------------

void SelfTest::stepShowPackage()
{
    QJsonObject details;
    const QString package = QDir(m_options.outputDir).filePath(QStringLiteral("service-exporte.lyne-show"));
    QFile::remove(package);

    const QString originalId = m_ctx.document->service().id;
    Service expected = m_ctx.document->service();
    expected.status = QStringLiteral("preparation");

    const QVariantMap exported = m_ctx.studio->exportService(QUrl::fromLocalFile(package));
    const bool exportOk = exported.value(QStringLiteral("ok")).toBool() && QFileInfo(package).size() > 100000;
    details.insert(QStringLiteral("export"), exported.value(QStringLiteral("message")).toString());
    details.insert(QStringLiteral("packageBytes"), QFileInfo(package).size());

    // On supprime le service, puis on le fait revenir depuis le paquet.
    const bool deleted = m_ctx.studio->deleteService(originalId) && !m_ctx.library->hasService(originalId)
        && !m_ctx.live->isServiceOpen();
    const QVariantMap imported = m_ctx.studio->importShow(QUrl::fromLocalFile(package));
    const bool importOk = imported.value(QStringLiteral("ok")).toBool();
    details.insert(QStringLiteral("import"), imported.value(QStringLiteral("message")).toString());

    const bool identical = m_ctx.document->service().id == originalId && m_ctx.document->service().toJson() == expected.toJson();
    const bool playable = m_ctx.live->goToItem(itemIndexOfKind(QStringLiteral("media"), 1))
        && m_ctx.live->programWarnings().isEmpty();
    m_ctx.media->stop();
    details.insert(QStringLiteral("identicalAfterImport"), identical);
    details.insert(QStringLiteral("mediaStillPlayable"), playable);

    // Sauvegarde manuelle de la base : la copie se rouvre et contient le service.
    const QString backupDir = QDir(m_options.outputDir).filePath(QStringLiteral("sauvegarde"));
    QDir(backupDir).removeRecursively();
    QDir().mkpath(backupDir);
    const QVariantMap backup = m_ctx.studio->backupLibrary(QUrl::fromLocalFile(backupDir + QStringLiteral("/lyne-studio.sqlite")));
    bool backupOk = backup.value(QStringLiteral("ok")).toBool();
    if (backupOk) {
        Library copy;
        backupOk = copy.open(backupDir) && copy.hasService(originalId)
            && copy.service(originalId).toJson() == m_ctx.document->service().toJson();
    }
    details.insert(QStringLiteral("libraryBackupReopens"), backupOk);

    record(QStringLiteral("Paquet .lyne-show : service exporté avec ses médias, supprimé, puis réimporté à l'identique ; base sauvegardée"),
           exportOk && deleted && importOk && identical && playable && backupOk, details);
}

// --- Critère 7 : télécommande sur le contrôle local -----------------------------------------------------

// Télécommande de l'autotest : parle le protocole 2 avec sa propre clé d'appareil.
namespace {

QString b64url(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

struct TestRemote {
    QWebSocket socket;
    EcdsaP256::KeyPair key = EcdsaP256::KeyPair::generate();
    QList<QJsonObject> received;
    std::function<bool(const std::function<bool()> &, int)> wait;
    qint64 sequence = 0;

    bool open(const QString &address)
    {
        QObject::connect(&socket, &QWebSocket::textMessageReceived, &socket, [this](const QString &text) {
            received.append(QJsonDocument::fromJson(text.toUtf8()).object());
        });
        socket.open(QUrl(address));
        return wait([this] { return !received.isEmpty(); }, 3000);
    }
    QJsonObject hello() const { return received.isEmpty() ? QJsonObject() : received.constFirst(); }
    void send(const QJsonObject &message) { socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact))); }

    QJsonObject waitFor(const QString &type, qsizetype from)
    {
        QJsonObject found;
        wait([&] {
            for (qsizetype i = from; i < received.size(); ++i) {
                if (received.at(i).value(QStringLiteral("type")).toString() == type) {
                    found = received.at(i);
                    return true;
                }
            }
            return false;
        }, 3000);
        return found;
    }

    // Première réponse qui n'est pas une diffusion d'état.
    QJsonObject request(const QJsonObject &message)
    {
        const qsizetype from = received.size();
        send(message);
        QJsonObject reply;
        wait([&] {
            for (qsizetype i = from; i < received.size(); ++i) {
                if (!received.at(i).value(QStringLiteral("type")).toString().startsWith(QLatin1String("state."))) {
                    reply = received.at(i);
                    return true;
                }
            }
            return false;
        }, 3000);
        return reply;
    }

    QJsonObject pairRequest(const QString &name, const QString &platform)
    {
        const QString publicKey = b64url(key.publicKey());
        const QByteArray proof = QStringLiteral("lyne-pair-v2\n%1\n%2\n%3\n%4")
                                     .arg(hello().value(QStringLiteral("installation_id")).toString(),
                                          hello().value(QStringLiteral("connection_id")).toString(),
                                          hello().value(QStringLiteral("nonce")).toString(), publicKey)
                                     .toUtf8();
        return { { QStringLiteral("type"), QStringLiteral("pair.request") }, { QStringLiteral("name"), name },
                 { QStringLiteral("platform"), platform }, { QStringLiteral("public_key"), publicKey },
                 { QStringLiteral("signature"), b64url(key.sign(proof)) } };
    }

    QJsonObject authenticate(const QString &deviceId)
    {
        const QString timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
        const QByteArray proof = QStringLiteral("lyne-auth-v2\n%1\n%2\n%3\n%4\n%5")
                                     .arg(hello().value(QStringLiteral("installation_id")).toString(), deviceId,
                                          hello().value(QStringLiteral("connection_id")).toString(),
                                          hello().value(QStringLiteral("nonce")).toString(), timestamp)
                                     .toUtf8();
        return request({ { QStringLiteral("type"), QStringLiteral("auth") }, { QStringLiteral("device_id"), deviceId },
                         { QStringLiteral("timestamp"), timestamp }, { QStringLiteral("signature"), b64url(key.sign(proof)) } });
    }

    // Résultat final d'une commande ; `accepted` indique si elle a d'abord été mise en file.
    QJsonObject command(const QString &name, bool *accepted = nullptr)
    {
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        const qsizetype from = received.size();
        send({ { QStringLiteral("type"), QStringLiteral("command") }, { QStringLiteral("protocol_version"), 2 },
               { QStringLiteral("command_id"), id }, { QStringLiteral("idempotency_key"), id },
               { QStringLiteral("sequence"), ++sequence }, { QStringLiteral("command"), name } });
        QJsonObject result;
        wait([&] {
            for (qsizetype i = from; i < received.size(); ++i) {
                const QJsonObject candidate = received.at(i);
                if (candidate.value(QStringLiteral("command_id")).toString() != id)
                    continue;
                if (candidate.value(QStringLiteral("status")).toString() == QLatin1String("accepted")) {
                    if (accepted)
                        *accepted = true;
                    continue;
                }
                result = candidate;
                return true;
            }
            return false;
        }, 3000);
        return result;
    }
};

QString statusOf(const QJsonObject &result)
{
    return result.value(QStringLiteral("status")).toString();
}

QString errorOf(const QJsonObject &reply)
{
    return reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
}

} // namespace

void SelfTest::stepControlServer()
{
    const QString title = QStringLiteral("Télécommande : jumelage approuvé sur le poste, clé d'appareil, capacités, commande confirmée, "
                                         "persistance, révocation, coupure sans faux succès");
    QJsonObject details;
    const int song = itemIndexOfKind(QStringLiteral("song"));
    m_ctx.live->goTo(song, 0);

    if (!m_ctx.control->start(0, false)) {
        details.insert(QStringLiteral("error"), m_ctx.control->errorText());
        record(title, false, details);
        return;
    }
    const auto wait = [this](const std::function<bool()> &condition, int ms) { return waitUntil(condition, ms); };

    TestRemote phone;
    phone.wait = wait;
    const bool hello = phone.open(m_ctx.control->address())
        && phone.hello().value(QStringLiteral("protocol_version")).toInt() == 2;
    const bool refusedUnpaired = errorOf(phone.command(QStringLiteral("show.next"))) == QLatin1String("not_authenticated")
        && m_ctx.live->liveSlide() == 0;

    // Secret du QR code : la demande apparaît sur le poste et rien n'est accordé avant l'approbation.
    const QString pairingId = m_ctx.control->pairingIdForTests();
    qsizetype from = phone.received.size();
    QJsonObject pairing = phone.pairRequest(QStringLiteral("Téléphone de l'autotest"), QStringLiteral("iPhone"));
    pairing.insert(QStringLiteral("pairing_id"), pairingId);
    pairing.insert(QStringLiteral("secret"), m_ctx.control->pairingSecretForTests());
    const bool pending = phone.request(pairing).value(QStringLiteral("type")).toString() == QLatin1String("pair.pending")
        && m_ctx.control->sessionCount() == 0 && m_ctx.control->deviceCount() == 0;
    const bool stillRefused = errorOf(phone.command(QStringLiteral("show.next"))) == QLatin1String("not_authenticated")
        && m_ctx.live->liveSlide() == 0;
    pump(300);
    QObject *banner = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("approvalBanner"));
    const bool bannerShown = banner && banner->property("visible").toBool();
    QJsonObject desk;
    capture(m_ctx.mainWindow, QStringLiteral("17-regie-demande-de-jumelage.png"), &desk);

    const bool approved = m_ctx.control->approve(pairingId, QStringLiteral("operator"));
    const QJsonObject paired = phone.waitFor(QStringLiteral("pair.approved"), from);
    const QString phoneId = paired.value(QStringLiteral("device_id")).toString();
    const bool pairedOk = approved && !phoneId.isEmpty() && !paired.contains(QStringLiteral("token"))
        && paired.value(QStringLiteral("role")).toString() == QLatin1String("operator");
    pump(200);
    const bool bannerGone = banner && !banner->property("visible").toBool();

    // Commande : mise en file, puis appliquée et reflétée sur le poste.
    bool accepted = false;
    const QJsonObject next = phone.command(QStringLiteral("show.next"), &accepted);
    const bool reflected = accepted && statusOf(next) == QLatin1String("applied") && m_ctx.live->liveSlide() == 1
        && next.value(QStringLiteral("applied_state_revision")).toDouble() > 1;

    // Second appareil par le code court, rôle Assistant : il avance, mais n'efface rien.
    TestRemote tablet;
    tablet.wait = wait;
    const bool helloTablet = tablet.open(m_ctx.control->address());
    const QString tabletPairing = m_ctx.control->pairingIdForTests();
    from = tablet.received.size();
    QJsonObject byCode = tablet.pairRequest(QStringLiteral("Tablette de l'assistant"), QStringLiteral("iPad"));
    byCode.insert(QStringLiteral("code"), m_ctx.control->pairingCode());
    tablet.request(byCode);
    m_ctx.control->approve(tabletPairing, QStringLiteral("assistant"));
    const bool assistantPaired = tablet.waitFor(QStringLiteral("pair.approved"), from).value(QStringLiteral("role")).toString()
        == QLatin1String("assistant");
    const bool assistantLimited = errorOf(tablet.command(QStringLiteral("output.clear_text"))) == QLatin1String("forbidden")
        && !m_ctx.live->isTextCleared();
    const bool assistantMoves = statusOf(tablet.command(QStringLiteral("show.previous"))) == QLatin1String("applied")
        && m_ctx.live->liveSlide() == 0;
    pump(300);
    capture(m_ctx.mainWindow, QStringLiteral("18-regie-telecommande.png"), &desk);

    // Un changement fait sur le poste est diffusé aux télécommandes, avec une révision croissante.
    const qsizetype before = phone.received.size();
    m_ctx.live->setBlack(true);
    const bool broadcast = waitUntil([&] {
        for (qsizetype i = before; i < phone.received.size(); ++i) {
            const QJsonObject message = phone.received.at(i);
            if (message.value(QStringLiteral("type")).toString() == QLatin1String("state.changed")
                && message.value(QStringLiteral("state")).toObject().value(QStringLiteral("black")).toBool())
                return true;
        }
        return false;
    }, 3000);
    m_ctx.live->setBlack(false);

    // Commandes média : refusées sans média, exécutées sur la vidéo à l'antenne.
    m_ctx.media->unload();
    const bool noMediaRefused = errorOf(phone.command(QStringLiteral("media.play"))) == QLatin1String("no_media");
    bool mediaControlled = false;
    if (m_ctx.live->goToItem(itemIndexOfKind(QStringLiteral("media"), 1))
        && waitUntil([this] { return m_ctx.media->isPlaying(); }, 8000)) {
        const bool paused = statusOf(phone.command(QStringLiteral("media.pause"))) == QLatin1String("applied")
            && waitUntil([this] { return m_ctx.media->stateName() == QLatin1String("paused"); }, 3000);
        const bool resumed = statusOf(phone.command(QStringLiteral("media.play"))) == QLatin1String("applied")
            && waitUntil([this] { return m_ctx.media->isPlaying(); }, 3000);
        const bool stopped = statusOf(phone.command(QStringLiteral("media.stop"))) == QLatin1String("applied")
            && waitUntil([this] { return !m_ctx.media->isPlaying(); }, 3000);
        mediaControlled = paused && resumed && stopped;
    }
    m_ctx.media->stop();
    m_ctx.live->goTo(song, 0);

    // Arrêt puis redémarrage du serveur : l'appareil est toujours autorisé, et se
    // reconnecte en signant un défi, sans nouveau jumelage.
    m_ctx.control->stop();
    const bool disconnected = waitUntil([&] { return phone.socket.state() == QAbstractSocket::UnconnectedState; }, 3000);
    const int slideAtCut = m_ctx.live->liveSlide();
    phone.socket.sendTextMessage(QStringLiteral("{\"type\":\"command\",\"protocol_version\":2,\"command_id\":\"x\","
                                                "\"idempotency_key\":\"x\",\"sequence\":99,\"command\":\"show.next\"}"));
    pump(300);
    const bool nothingAfterCut = m_ctx.live->liveSlide() == slideAtCut;

    bool persisted = false;
    bool revoked = false;
    if (m_ctx.control->start(0, false)) {
        TestRemote back;
        back.wait = wait;
        back.key = phone.key;
        persisted = m_ctx.control->deviceCount() == 2 && back.open(m_ctx.control->address())
            && back.authenticate(phoneId).value(QStringLiteral("type")).toString() == QLatin1String("auth.ok")
            && statusOf(back.command(QStringLiteral("show.next"))) == QLatin1String("applied");
        pump(200);
        capture(m_ctx.mainWindow, QStringLiteral("18b-regie-appareils-jumeles.png"), &desk);

        // Révocation : la session se ferme aussitôt et la clé ne vaut plus rien.
        const qsizetype mark = back.received.size();
        const bool done = m_ctx.control->revokeDevice(phoneId);
        const bool told = !back.waitFor(QStringLiteral("revoked"), mark).isEmpty()
            && waitUntil([&] { return back.socket.state() == QAbstractSocket::UnconnectedState; }, 3000);
        TestRemote again;
        again.wait = wait;
        again.key = phone.key;
        revoked = done && told && again.open(m_ctx.control->address())
            && errorOf(again.authenticate(phoneId)) == QLatin1String("device_revoked");
        m_ctx.live->goTo(song, 0);
    }
    m_ctx.control->stop();

    details.insert(QStringLiteral("hello"), hello && helloTablet);
    details.insert(QStringLiteral("refusedBeforePairing"), refusedUnpaired);
    details.insert(QStringLiteral("waitsForApproval"), pending && stillRefused);
    details.insert(QStringLiteral("requestShownOnStation"), bannerShown && bannerGone);
    details.insert(QStringLiteral("pairedWithoutToken"), pairedOk);
    details.insert(QStringLiteral("commandAcceptedThenApplied"), reflected);
    details.insert(QStringLiteral("assistantCapabilities"), assistantPaired && assistantLimited && assistantMoves);
    details.insert(QStringLiteral("stateBroadcast"), broadcast);
    details.insert(QStringLiteral("mediaRefusedWithoutMedia"), noMediaRefused);
    details.insert(QStringLiteral("mediaControlled"), mediaControlled);
    details.insert(QStringLiteral("disconnectionSeen"), disconnected);
    details.insert(QStringLiteral("nothingAcceptedAfterCut"), nothingAfterCut);
    details.insert(QStringLiteral("deviceSurvivesServerRestart"), persisted);
    details.insert(QStringLiteral("revocationImmediate"), revoked);
    record(title,
           hello && helloTablet && refusedUnpaired && pending && stillRefused && bannerShown && bannerGone && pairedOk && reflected
               && assistantPaired && assistantLimited && assistantMoves && broadcast && noMediaRefused && mediaControlled
               && disconnected && nothingAfterCut && persisted && revoked,
           details);

    stepRemotePage();
}

// --- Lyne Remote : la page est servie par le poste, le QR code mène au jumelage -----------------

// --- Lyne Admin --------------------------------------------------------------------------------

void SelfTest::stepCloud()
{
    CloudSync *cloud = m_ctx.cloud;
    QObject *dialog = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("cloudDialog"));
    if (dialog)
        QMetaObject::invokeMethod(dialog, "open");
    pump(500);

    // --- Par défaut : le poste n'est relié à rien et ne parle à aucun serveur -----------------
    QJsonObject offline;
    const bool unlinked = !cloud->isLinked() && cloud->status() == QLatin1String("unlinked") && cloud->services().isEmpty();
    cloud->signIn(QStringLiteral("http://admin.exemple.org"), QStringLiteral("personne@exemple.org"), QStringLiteral("x"));
    pump(300);
    const bool clearRefused = cloud->enrollError().contains(QStringLiteral("https://")) && !cloud->isSigningIn() && !cloud->isSignedIn();
    capture(m_ctx.mainWindow, QStringLiteral("22-regie-lyne-admin-non-relie.png"), &offline);
    offline.insert(QStringLiteral("available"), cloud->isAvailable());
    offline.insert(QStringLiteral("keyLocation"), cloud->keyLocation());
    offline.insert(QStringLiteral("dialog"), dialog != nullptr);
    offline.insert(QStringLiteral("clearTextAddressRefused"), clearRefused);
    cloud->cancelSignIn();
    record(QStringLiteral("Lyne Admin : poste non relié par défaut, adresse en clair refusée"),
           dialog && unlinked && clearRefused, offline);

    // --- Contre une vraie API d'essai : inscription, publication, révision, retrait ------------
    const QString name = QStringLiteral("Lyne Admin : inscription (clé dans un trousseau), publication et révision contre la vraie API, retrait");
    const QString password = qEnvironmentVariable("LYNE_E2E_PASSWORD");
    if (m_options.apiUrl.isEmpty() || m_options.apiEmail.isEmpty() || password.isEmpty()) {
        if (dialog)
            QMetaObject::invokeMethod(dialog, "close");
        skip(name, QStringLiteral("aucune API d'essai fournie (tools/sync-e2e.sh la prépare)"));
        return;
    }
    if (!cloud->isAvailable()) {
        if (dialog)
            QMetaObject::invokeMethod(dialog, "close");
        skip(name, cloud->unavailableReason());
        return;
    }

    QJsonObject details;
    cloud->signIn(m_options.apiUrl, m_options.apiEmail, password);
    waitUntil([&] { return cloud->isSignedIn() || (!cloud->isSigningIn() && !cloud->enrollError().isEmpty()); }, 15000);
    // De préférence l'organisation où les essais de bout en bout viennent de publier (services et médias à recevoir).
    QString organizationId;
    for (const QVariant &entry : cloud->organizations()) {
        const QVariantMap organization = entry.toMap();
        if (!organization.value(QStringLiteral("canEnroll")).toBool())
            continue;
        if (organizationId.isEmpty() || organization.value(QStringLiteral("name")).toString().startsWith(QStringLiteral("Assemblée de bout en bout")))
            organizationId = organization.value(QStringLiteral("organizationId")).toString();
    }
    const bool signedIn = cloud->isSignedIn() && !organizationId.isEmpty();
    pump(300);
    capture(m_ctx.mainWindow, QStringLiteral("23-regie-lyne-admin-organisations.png"), &details);
    if (signedIn)
        cloud->enroll(organizationId, QStringLiteral("Poste de l'autotest"));
    waitUntil([&] { return cloud->isLinked() || (!cloud->isSigningIn() && !cloud->enrollError().isEmpty()); }, 15000);
    const bool linked = cloud->isLinked();
    details.insert(QStringLiteral("signedIn"), signedIn);
    details.insert(QStringLiteral("linked"), linked);
    details.insert(QStringLiteral("enrollError"), cloud->enrollError());
    if (!linked) {
        record(name, false, details);
        return;
    }
    waitUntil([&] { return !cloud->isBusy(); }, 60000);

    // Si un autre poste a publié un service avec une vidéo (le bout en bout le fait), elle doit être arrivée
    // ici et avoir passé le VRAI test de décodage de ce poste, écran allumé.
    QString receivedVideo;
    bool receivedVideoPlays = false;
    for (const MediaAsset &asset : m_ctx.library->media()) {
        if (asset.name == QLatin1String("lyne-mire-h264-aac") && asset.id != m_videoId) {
            receivedVideo = asset.name;
            receivedVideoPlays = asset.kind == QLatin1String("video") && asset.durationMs > 0 && asset.width > 0 && asset.exists()
                && asset.managed && asset.path.startsWith(m_ctx.library->mediaDirectory());
        }
    }
    details.insert(QStringLiteral("receivedVideo"), receivedVideo);
    details.insert(QStringLiteral("receivedVideoPassedDecodeTest"), receivedVideoPlays);

    // Le service ouvert par l'autotest est publié, puis modifié, puis republié.
    const QString serviceId = m_ctx.document->service().id;
    const bool wasLocal = cloud->serviceStateOf(serviceId) == QLatin1String("local");
    const bool queued = cloud->publish(serviceId).value(QStringLiteral("ok")).toBool();
    const bool published = waitUntil([&] { return cloud->serviceStateOf(serviceId) == QLatin1String("synced"); }, 20000);
    m_ctx.document->setNotes(QStringLiteral("Note ajoutée par l'autotest après la première publication."));
    pump(200);
    const bool modified = cloud->serviceStateOf(serviceId) == QLatin1String("modified");
    const bool requeued = cloud->publish(serviceId).value(QStringLiteral("ok")).toBool();
    const bool republished = waitUntil([&] { return cloud->serviceStateOf(serviceId) == QLatin1String("synced"); }, 20000);
    QString label;
    for (const QVariant &entry : cloud->services()) {
        if (entry.toMap().value(QStringLiteral("serviceId")).toString() == serviceId)
            label = entry.toMap().value(QStringLiteral("stateLabel")).toString();
    }
    pump(400);
    capture(m_ctx.mainWindow, QStringLiteral("24-regie-lyne-admin-publie.png"), &details);

    // Rien de secret dans le journal technique.
    bool leaked = false;
    if (auto *journal = Journal::instance()) {
        for (const Journal::Entry &entry : journal->entries())
            leaked = leaked || entry.message.contains(password);
    }

    // Le service de l'autotest cite des médias de ce poste : ils ont dû être déposés avec lui.
    int mediaSent = 0;
    for (const SyncMediaState &media : cloud->store().mediaStates())
        mediaSent += media.state == QLatin1String("uploaded") ? 1 : 0;

    // Délier : le lien est oublié, la clé détruite, le service reste.
    const QString keyLabel = cloud->link().keyLabel;
    const bool unlinkedAgain = cloud->unlink().value(QStringLiteral("ok")).toBool() && !cloud->isLinked();
    const bool serviceKept = m_ctx.library->hasService(serviceId);
    pump(200);
    if (dialog)
        QMetaObject::invokeMethod(dialog, "close");
    pump(200);

    details.insert(QStringLiteral("wasLocal"), wasLocal);
    details.insert(QStringLiteral("published"), queued && published);
    details.insert(QStringLiteral("modifiedSeen"), modified);
    details.insert(QStringLiteral("republished"), requeued && republished);
    details.insert(QStringLiteral("stateLabel"), label);
    details.insert(QStringLiteral("passwordInJournal"), leaked);
    details.insert(QStringLiteral("unlinked"), unlinkedAgain);
    details.insert(QStringLiteral("serviceKept"), serviceKept);
    details.insert(QStringLiteral("keyLabelWasSet"), !keyLabel.isEmpty());
    details.insert(QStringLiteral("mediaSentWithTheService"), mediaSent);
    record(name,
           wasLocal && queued && published && modified && requeued && republished && label.contains(QStringLiteral("révision 2")) && !leaked
               && unlinkedAgain && serviceKept && mediaSent > 0 && (receivedVideo.isEmpty() || receivedVideoPlays),
           details);
}

void SelfTest::stepRemotePage()
{
    const QString name = QStringLiteral("Lyne Remote : page servie par le poste, QR code de jumelage affiché");
    QJsonObject details;

    if (!m_ctx.control->start(0, false)) {
        details.insert(QStringLiteral("error"), m_ctx.control->errorText());
        record(name, false, details);
        return;
    }
    if (!m_ctx.control->isRemoteAvailable()) {
        const QString reason = m_ctx.control->remoteStatus();
        m_ctx.control->stop();
        skip(name, reason);
        return;
    }

    // Requête HTTP brute, comme le ferait le navigateur d'un téléphone.
    const QUrl page(m_ctx.control->remoteUrl());
    const auto fetch = [&](const QByteArray &path) {
        QTcpSocket socket;
        socket.connectToHost(page.host(), quint16(page.port()));
        QByteArray data;
        if (!socket.waitForConnected(3000))
            return data;
        socket.write("GET " + path + " HTTP/1.1\r\nHost: " + page.host().toUtf8() + ":" + QByteArray::number(page.port()) + "\r\n\r\n");
        waitUntil([&] {
            data += socket.readAll();
            return socket.state() == QAbstractSocket::UnconnectedState;
        }, 4000);
        data += socket.readAll();
        return data;
    };

    const QByteArray index = fetch("/");
    const bool indexOk = index.startsWith("HTTP/1.1 200") && index.contains("Lyne Remote") && index.contains("<script");
    const QByteArray manifest = fetch("/manifest.webmanifest");
    const bool manifestOk = manifest.startsWith("HTTP/1.1 200") && manifest.contains("application/manifest+json");
    const QJsonObject config = QJsonDocument::fromJson(fetch("/config.json").split('\n').constLast()).object();
    const bool configOk = config.value(QStringLiteral("ws_port")).toInt() == m_ctx.control->port()
        && config.value(QStringLiteral("protocol_version")).toInt() == 2;
    const bool escapeRefused = fetch("/../lyne-studio").startsWith("HTTP/1.1 404");

    // Le script principal référencé par la page est bien servi lui aussi.
    bool scriptOk = false;
    const qsizetype src = index.indexOf("src=\"");
    if (src >= 0) {
        QByteArray scriptPath = index.mid(src + 5, index.indexOf('"', src + 5) - src - 5);
        if (scriptPath.startsWith("./"))
            scriptPath.remove(0, 1);
        const QByteArray script = fetch(scriptPath);
        scriptOk = script.startsWith("HTTP/1.1 200") && script.contains("text/javascript");
        details.insert(QStringLiteral("script"), QString::fromUtf8(scriptPath));
        details.insert(QStringLiteral("scriptBytes"), script.size());
    }

    // Le QR code de jumelage s'affiche dans la fenêtre « Télécommandes ».
    const QString pairingUrl = m_ctx.control->pairingUrl();
    // Le secret du QR code est dans le fragment de l'adresse, jamais dans la requête.
    const bool urlOk = pairingUrl.startsWith(m_ctx.control->remoteUrl() + QLatin1Char('#')) && pairingUrl.contains(QStringLiteral("v=2"))
        && pairingUrl.contains(m_ctx.control->pairingIdForTests()) && !pairingUrl.left(pairingUrl.indexOf(QLatin1Char('#'))).contains(QLatin1Char('?'));
    // Un nom d'hôte qui n'est pas celui du poste n'obtient pas la page.
    QTcpSocket intruder;
    intruder.connectToHost(page.host(), quint16(page.port()));
    QByteArray misdirected;
    if (intruder.waitForConnected(3000)) {
        intruder.write("GET / HTTP/1.1\r\nHost: regie.attaquant.example\r\n\r\n");
        waitUntil([&] {
            misdirected += intruder.readAll();
            return intruder.state() == QAbstractSocket::UnconnectedState;
        }, 3000);
    }
    const bool hostChecked = misdirected.startsWith("HTTP/1.1 421");
    bool qrShown = false;
    if (QObject *dialog = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("remoteDialog"))) {
        QMetaObject::invokeMethod(dialog, "open");
        pump(600);
        if (QObject *qr = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("pairingQr")))
            qrShown = qr->property("status").toInt() == 1 /* Image.Ready */ && qr->property("visible").toBool();
        QJsonObject desk;
        capture(m_ctx.mainWindow, QStringLiteral("19-regie-qr-code.png"), &desk);
        QMetaObject::invokeMethod(dialog, "close");
        pump(300);
    }
    m_ctx.control->stop();

    details.insert(QStringLiteral("index"), indexOk);
    details.insert(QStringLiteral("manifest"), manifestOk);
    details.insert(QStringLiteral("config"), configOk);
    details.insert(QStringLiteral("mainScript"), scriptOk);
    details.insert(QStringLiteral("escapeRefused"), escapeRefused);
    details.insert(QStringLiteral("pairingSecretInFragmentOnly"), urlOk);
    details.insert(QStringLiteral("foreignHostRefused"), hostChecked);
    details.insert(QStringLiteral("qrCodeShown"), qrShown);
    details.insert(QStringLiteral("note"),
                   QStringLiteral("Page vérifiée par requêtes HTTP sur la boucle locale ; aucun téléphone réel n'a été essayé ici."));
    record(name, indexOk && manifestOk && configOk && scriptOk && escapeRefused && urlOk && hostChecked && qrShown, details);
}

void SelfTest::stepObs()
{
    if (m_options.obsPort <= 0)
        return;
    m_ctx.obs->setHost(QStringLiteral("127.0.0.1"));
    m_ctx.obs->setPort(m_options.obsPort);
    m_ctx.obs->setPassword(m_options.obsPassword);
    m_ctx.obs->connectDevice();
    waitUntil([this] { return m_ctx.obs->isConnected() || m_ctx.obs->connection() == DeviceAdapter::Connection::Failed; }, 8000);
    if (m_ctx.obs->isConnected())
        waitUntil([this] { return m_ctx.obs->isStreamKnown() && !m_ctx.obs->scenes().isEmpty(); }, 4000);
    const bool ok = m_ctx.obs->isConnected() && m_ctx.obs->isStreamKnown();
    const QJsonObject details = m_ctx.obs->diagnostics();
    m_ctx.obs->disconnectDevice();
    record(QStringLiteral("Connexion OBS WebSocket et lecture d'état"), ok, details);
}

// --- Critère 6 : débranchement puis reconnexion d'un écran ------------------------------------------------

void SelfTest::stepHotplug()
{
    if (m_options.hotplugSeconds <= 0)
        return;
    const QString name = QStringLiteral("Écran débranché puis rebranché : avertissement, service conservé, sortie rétablie");
    QJsonObject details;

    if (!m_ctx.audienceOutput->isActive() || m_ctx.audienceOutput->modeKey() != QLatin1String("borderless")) {
        skip(name, QStringLiteral("la sortie Assemblée n'est pas sur un écran dédié"));
        return;
    }

    const int song = itemIndexOfKind(QStringLiteral("song"));
    m_ctx.live->goTo(song, 3);
    pump(300);
    const QVariantMap programBefore = m_ctx.live->programSlide();
    const QJsonObject serviceBefore = m_ctx.document->service().toJson();
    const QString targetName = m_ctx.audienceOutput->targetScreenName();
    // Avant la coupure : la sortie affiche, la diapositive est donc réellement en direct.
    const bool liveBeforeLoss = m_ctx.air->isLive();
    details.insert(QStringLiteral("liveBeforeLoss"), liveBeforeLoss);

    QElapsedTimer clock;
    clock.start();
    const int budget = m_options.hotplugSeconds * 1000;

    out() << "HOTPLUG: sortie ouverte sur \"" << targetName << "\" — débranchez l'écran maintenant\n" << Qt::flush;
    const bool lost = waitUntil([this] { return m_ctx.audienceOutput->isTargetLost(); }, budget);
    details.insert(QStringLiteral("lostDetected"), lost);
    details.insert(QStringLiteral("windowRemovedWhenLost"), audienceWindow() == nullptr);

    bool restored = false;
    bool navigatedWhileLost = false;
    QJsonObject captureDetails;
    QImage after;
    bool badgeFellWhenLost = false;
    bool liveAgainOnceConfirmed = false;
    if (lost) {
        pump(400);
        capture(m_ctx.mainWindow, QStringLiteral("20-regie-ecran-perdu.png"), &details);
        // Écran perdu : plus rien ne dit « EN DIRECT » ; le moniteur, la barre d'état et l'état d'antenne s'accordent.
        const QQuickItem *monitor = uiItem(QStringLiteral("liveMonitor"));
        const QQuickItem *room = uiItem(QStringLiteral("roomSegment"));
        badgeFellWhenLost = !m_ctx.air->isLive() && m_ctx.air->program() == QLatin1String("program")
            && m_ctx.air->programNote() == QStringLiteral("écran déconnecté")
            && monitor && monitor->property("zone").toString() == QStringLiteral("AU PROGRAMME")
            && room && room->property("text").toString().contains(QStringLiteral("déconnecté"));
        details.insert(QStringLiteral("roomTextWhenLost"), room ? room->property("text").toString() : QString());
        // La régie reste utilisable pendant la coupure.
        navigatedWhileLost = m_ctx.live->next() && m_ctx.live->previous();

        out() << "HOTPLUG: perte détectée — rebranchez l'écran maintenant\n" << Qt::flush;
        restored = waitUntil([this] {
            return m_ctx.audienceOutput->isActive() && audienceWindow() && audienceWindow()->isExposed();
        }, qMax(1000, budget - int(clock.elapsed())));
        if (restored) {
            // « En direct » ne revient qu'avec la confirmation du moteur sur l'écran retrouvé.
            liveAgainOnceConfirmed = waitUntil([this] { return m_ctx.audienceOutput->isShowing() && m_ctx.air->isLive(); }, 6000);
            pump(900);
            after = capture(audienceWindow(), QStringLiteral("21-sortie-apres-reconnexion.png"), &captureDetails);
            details.insert(QStringLiteral("restoredOnScreen"), audienceWindow()->screen() ? audienceWindow()->screen()->name() : QString());
            out() << "HOTPLUG: sortie rétablie\n" << Qt::flush;
        }
    }

    const bool preserved = m_ctx.live->programSlide() == programBefore && m_ctx.document->service().toJson() == serviceBefore;
    details.insert(QStringLiteral("restored"), restored);
    details.insert(QStringLiteral("navigationWorkedWhileLost"), navigatedWhileLost);
    details.insert(QStringLiteral("serviceAndProgramPreserved"), preserved);
    details.insert(QStringLiteral("badgeFellWhenLost"), badgeFellWhenLost);
    details.insert(QStringLiteral("liveAgainOnceConfirmed"), liveAgainOnceConfirmed);
    record(name, lost && restored && navigatedWhileLost && preserved && liveBeforeLoss && badgeFellWhenLost && liveAgainOnceConfirmed
                     && brightest(after) > kContentThreshold, details);
}

// --- Critère 1, de bout en bout : arrêt puis redémarrage du programme -------------------------------------

void SelfTest::stepPrepareForRestart()
{
    const int bible = itemIndexOfKind(QStringLiteral("bible"));
    const bool live = m_ctx.live->goTo(bible, 1);
    pump(500);  // laisse la session enregistrer sa position

    // Une dernière retouche, juste avant l'arrêt brutal qui termine cette phase : elle doit être là à la relance.
    const QString lastEdit = m_ctx.studio->addObject(bible, 0, QStringLiteral("text"));
    const bool edited = !lastEdit.isEmpty()
        && m_ctx.studio->updateObject(bible, 0, lastEdit, { { QStringLiteral("text"), QStringLiteral("Retouche faite juste avant l'arrêt brutal") } });

    const QJsonObject expected {
        { QStringLiteral("service"), m_ctx.document->service().toJson() },
        { QStringLiteral("resumeLabel"), QStringLiteral("%1 — %2").arg(m_ctx.live->liveItemTitle(), m_ctx.live->liveSlideLabel()) },
        { QStringLiteral("item"), bible },
        { QStringLiteral("slide"), 1 },
    };
    QFile file(QDir(m_options.outputDir).filePath(QStringLiteral("attendu.json")));
    const bool written = file.open(QIODevice::WriteOnly | QIODevice::Truncate)
        && file.write(QJsonDocument(expected).toJson()) > 0;

    record(QStringLiteral("Service préparé, mis à l'antenne et retouché juste avant un arrêt brutal du programme"), live && edited && written, {
        { QStringLiteral("items"), int(m_ctx.document->service().items.size()) },
        { QStringLiteral("position"), expected.value(QStringLiteral("resumeLabel")) },
        { QStringLiteral("lastEdit"), edited },
    });

    // Une télécommande est jumelée avant l'arrêt : elle devra figurer encore à la relance.
    bool paired = false;
    if (m_ctx.control->start(0, false)) {
        TestRemote phone;
        phone.wait = [this](const std::function<bool()> &condition, int ms) { return waitUntil(condition, ms); };
        if (phone.open(m_ctx.control->address())) {
            const QString pairingId = m_ctx.control->pairingIdForTests();
            const qsizetype from = phone.received.size();
            QJsonObject request = phone.pairRequest(QStringLiteral("Téléphone persistant"), QStringLiteral("Android"));
            request.insert(QStringLiteral("pairing_id"), pairingId);
            request.insert(QStringLiteral("secret"), m_ctx.control->pairingSecretForTests());
            phone.request(request);
            paired = m_ctx.control->approve(pairingId, QStringLiteral("assistant"))
                && !phone.waitFor(QStringLiteral("pair.approved"), from).isEmpty();
        }
        m_ctx.control->stop();
    }
    record(QStringLiteral("Télécommande jumelée avant l'arrêt du programme"), paired,
           { { QStringLiteral("devices"), m_ctx.control->deviceCount() } });
}

void SelfTest::stepVerifyAfterClose()
{
    QJsonObject details;
    QFile file(QDir(m_options.outputDir).filePath(QStringLiteral("attendu-fermeture.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        record(QStringLiteral("Après une fermeture normale : déroulé retrouvé"), false,
               { { QStringLiteral("error"), QStringLiteral("attendu-fermeture.json introuvable : lancer d'abord la phase « reopen »") } });
        return;
    }
    const QJsonObject expected = QJsonDocument::fromJson(file.readAll()).object();
    pump(600);
    const Service &service = m_ctx.document->service();
    const bool reopened = m_ctx.live->isServiceOpen();
    const bool identical = service.toJson() == expected.value(QStringLiteral("service")).toObject();
    QStringList kinds;
    for (const ServiceItem &item : service.items)
        kinds << item.kind;
    const bool everyKind = kinds.contains(QStringLiteral("song")) && kinds.contains(QStringLiteral("bible"))
        && kinds.contains(QStringLiteral("media")) && kinds.contains(QStringLiteral("announcement"))
        && kinds.contains(QStringLiteral("presentation")) && kinds.contains(QStringLiteral("countdown"))
        && kinds.contains(QStringLiteral("sequence"));
    // La timeline de la séquence et ses médias sont restés liés : rien d'introuvable.
    const int sequenceIndex = int(kinds.indexOf(QStringLiteral("sequence")));
    const QVariantMap sequenceSlide = sequenceIndex >= 0 ? m_ctx.live->resolvedSlide(sequenceIndex, 0) : QVariantMap();
    const bool sequenceLinked = sequenceIndex >= 0 && sequenceSlide.value(QStringLiteral("missingMedia")).toStringList().isEmpty()
        && sequenceSlide.value(QStringLiteral("sequenceMedia")).toMap().size() == 2
        && sequenceSlide.value(QStringLiteral("durationMs")).toLongLong() > 0;
    details.insert(QStringLiteral("sequenceLinked"), sequenceLinked);
    const bool offered = m_ctx.live->isResumeAvailable() && !m_ctx.live->isOnAir()
        && m_ctx.live->resumeLabel() == expected.value(QStringLiteral("resumeLabel")).toString();
    const bool resumed = offered && m_ctx.live->resume() && m_ctx.live->liveItem() == expected.value(QStringLiteral("item")).toInt()
        && m_ctx.live->liveSlide() == expected.value(QStringLiteral("slide")).toInt();
    details.insert(QStringLiteral("reopenedAutomatically"), reopened);
    details.insert(QStringLiteral("identical"), identical);
    details.insert(QStringLiteral("kinds"), QJsonArray::fromStringList(kinds));
    details.insert(QStringLiteral("resumeOffered"), offered);
    details.insert(QStringLiteral("resumedAtSamePosition"), resumed);
    capture(m_ctx.mainWindow, QStringLiteral("21-regie-apres-fermeture.png"), &details);
    record(QStringLiteral("Après une fermeture normale puis une relance : même déroulé (chant, passage, médias, annonce, séquence et ses médias liés, présentation), "
                          "reprise proposée à la même position"),
           reopened && identical && everyKind && sequenceLinked && offered && resumed, details);
}

void SelfTest::stepVerifyAfterRestart()
{
    QJsonObject details;
    QFile file(QDir(m_options.outputDir).filePath(QStringLiteral("attendu.json")));
    if (!file.open(QIODevice::ReadOnly)) {
        record(QStringLiteral("Après redémarrage : service retrouvé à l'identique"), false,
               { { QStringLiteral("error"), QStringLiteral("attendu.json introuvable : lancer d'abord la phase « prepare »") } });
        return;
    }
    const QJsonObject expected = QJsonDocument::fromJson(file.readAll()).object();

    pump(600);
    const bool reopened = m_ctx.live->isServiceOpen();
    const bool identical = m_ctx.document->service().toJson() == expected.value(QStringLiteral("service")).toObject();
    details.insert(QStringLiteral("reopenedAutomatically"), reopened);
    details.insert(QStringLiteral("identical"), identical);
    details.insert(QStringLiteral("items"), int(m_ctx.document->service().items.size()));
    // La retouche faite juste avant l'arrêt brutal est bien là.
    bool lastEditKept = false;
    for (const ServiceItem &item : m_ctx.document->service().items) {
        for (const Slide &slide : item.slides) {
            const QJsonArray objects = slide.content.value(QStringLiteral("objects")).toArray();
            for (const QJsonValue &object : objects)
                lastEditKept = lastEditKept || object.toObject().value(QStringLiteral("text")).toString() == QStringLiteral("Retouche faite juste avant l'arrêt brutal");
        }
    }
    details.insert(QStringLiteral("lastEditBeforeCrashKept"), lastEditKept);
    record(QStringLiteral("Après un arrêt brutal : dernier service rouvert, ordre, contenus et dernière retouche identiques"),
           reopened && identical && lastEditKept, details);

    QJsonObject resume;
    const bool offered = m_ctx.live->isResumeAvailable() && !m_ctx.live->isOnAir();
    const bool labelMatches = m_ctx.live->resumeLabel() == expected.value(QStringLiteral("resumeLabel")).toString();
    capture(m_ctx.mainWindow, QStringLiteral("20-regie-reprise.png"), &resume);
    const bool resumed = m_ctx.live->resume() && m_ctx.live->liveItem() == expected.value(QStringLiteral("item")).toInt()
        && m_ctx.live->liveSlide() == expected.value(QStringLiteral("slide")).toInt();
    resume.insert(QStringLiteral("offeredWithoutGoingLive"), offered);
    resume.insert(QStringLiteral("label"), m_ctx.live->resumeLabel());
    resume.insert(QStringLiteral("resumedAtSamePosition"), resumed);
    record(QStringLiteral("Après redémarrage : reprise proposée à la dernière position, rien envoyé sans l'opérateur"),
           offered && labelMatches && resumed, resume);

    // Les télécommandes jumelées avant l'arrêt sont toujours autorisées, sans session ouverte.
    QString deviceName;
    QString deviceRole;
    const QVariantList devices = m_ctx.control->devices();
    for (const QVariant &device : devices) {
        if (device.toMap().value(QStringLiteral("name")).toString() == QStringLiteral("Téléphone persistant")) {
            deviceName = device.toMap().value(QStringLiteral("name")).toString();
            deviceRole = device.toMap().value(QStringLiteral("role")).toString();
        }
    }
    // Cette phase se termine par une fermeture normale du programme : la phase « reopen-closed » vérifie
    // qu'à la relance suivante le déroulé et la position sont là.
    const QJsonObject afterClose {
        { QStringLiteral("service"), m_ctx.document->service().toJson() },
        { QStringLiteral("resumeLabel"), QStringLiteral("%1 — %2").arg(m_ctx.live->liveItemTitle(), m_ctx.live->liveSlideLabel()) },
        { QStringLiteral("item"), m_ctx.live->liveItem() },
        { QStringLiteral("slide"), m_ctx.live->liveSlide() },
    };
    QFile closeFile(QDir(m_options.outputDir).filePath(QStringLiteral("attendu-fermeture.json")));
    if (closeFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        closeFile.write(QJsonDocument(afterClose).toJson());

    record(QStringLiteral("Après redémarrage : la télécommande jumelée est toujours autorisée, avec son rôle"),
           !deviceName.isEmpty() && deviceRole == QLatin1String("assistant") && m_ctx.control->sessionCount() == 0
               && m_ctx.control->store().openSessionCount() == 0,
           { { QStringLiteral("device"), deviceName }, { QStringLiteral("role"), deviceRole } });
}

} // namespace lyne
