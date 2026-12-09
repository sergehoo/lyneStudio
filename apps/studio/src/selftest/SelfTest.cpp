#include "selftest/SelfTest.h"

#include "control/LocalControlServer.h"
#include "core/Journal.h"
#include "hardware/SerialPortScanner.h"
#include "hardware/encoders/ObsWebSocketAdapter.h"
#include "media/MediaCapabilities.h"
#include "media/MediaEngine.h"
#include "media/MediaProbe.h"
#include "outputs/NativeWindowTools.h"
#include "outputs/OutputController.h"
#include "outputs/ScreenManager.h"
#include "presentation/LiveState.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonDocument>
#include <QQuickView>
#include <QQuickWindow>
#include <QScreen>
#include <QSysInfo>
#include <QTextStream>
#include <QThread>
#include <QWebSocket>

#include <functional>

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

QString visibilityText(QWindow::Visibility visibility)
{
    switch (visibility) {
    case QWindow::Hidden:
        return QStringLiteral("hidden");
    case QWindow::Windowed:
        return QStringLiteral("windowed");
    case QWindow::Minimized:
        return QStringLiteral("minimized");
    case QWindow::Maximized:
        return QStringLiteral("maximized");
    case QWindow::FullScreen:
        return QStringLiteral("fullscreen");
    case QWindow::AutomaticVisibility:
        break;
    }
    return QStringLiteral("automatic");
}

// Luminosité d'une capture, mesurée sur une grille de points en ignorant les
// bords : sert à distinguer un écran noir d'un contenu affiché.
void analyse(const QImage &image, double *meanLuma, int *maxChannel)
{
    constexpr int kGrid = 32;
    double sum = 0.0;
    int peak = 0;
    int count = 0;
    for (int gy = 1; gy < kGrid; ++gy) {
        for (int gx = 1; gx < kGrid; ++gx) {
            const QRgb pixel = image.pixel(image.width() * gx / kGrid, image.height() * gy / kGrid);
            sum += 0.2126 * qRed(pixel) + 0.7152 * qGreen(pixel) + 0.0722 * qBlue(pixel);
            peak = qMax(peak, qMax(qRed(pixel), qMax(qGreen(pixel), qBlue(pixel))));
            ++count;
        }
    }
    *meanLuma = count ? sum / count : 0.0;
    *maxChannel = peak;
}

constexpr int kBlackThreshold = 10;   // au plus : c'est du noir
constexpr int kContentThreshold = 60; // au moins : quelque chose est affiché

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
    m_steps.append(QJsonObject {
        { QStringLiteral("name"), name },
        { QStringLiteral("ok"), ok },
        { QStringLiteral("details"), details },
    });
    out() << (ok ? "[OK]    " : "[ÉCHEC] ") << name << '\n' << Qt::flush;
}

QString SelfTest::targetScreenId() const
{
    if (m_options.screenFilter.isEmpty())
        return m_ctx.screens->primaryId();
    const auto screens = m_ctx.screens->screens();
    for (const ScreenInfo &info : screens) {
        if (info.name.contains(m_options.screenFilter, Qt::CaseInsensitive))
            return info.id;
    }
    return {};
}

bool SelfTest::grab(QQuickWindow *window, const QString &fileName, QJsonObject *details)
{
    if (!window) {
        details->insert(QStringLiteral("captureError"), QStringLiteral("fenêtre absente"));
        return false;
    }

    const QImage image = window->grabWindow();
    if (image.isNull()) {
        details->insert(QStringLiteral("captureError"), QStringLiteral("capture vide"));
        return false;
    }

    double meanLuma = 0.0;
    int maxChannel = 0;
    analyse(image, &meanLuma, &maxChannel);

    const QString path = QDir(m_options.outputDir).filePath(fileName);
    const bool saved = image.save(path);
    details->insert(QStringLiteral("capture"), fileName);
    details->insert(QStringLiteral("captureSize"), QStringLiteral("%1x%2").arg(image.width()).arg(image.height()));
    details->insert(QStringLiteral("meanLuma"), qRound(meanLuma * 10.0) / 10.0);
    details->insert(QStringLiteral("maxChannel"), maxChannel);
    return saved;
}

bool SelfTest::openOutput(const QString &mode, QJsonObject *details)
{
    const QString id = targetScreenId();
    if (id.isEmpty()) {
        details->insert(QStringLiteral("error"), QStringLiteral("écran cible introuvable : %1").arg(m_options.screenFilter));
        return false;
    }
    if (!m_ctx.output->open(id, mode)) {
        details->insert(QStringLiteral("error"), QStringLiteral("ouverture de la sortie refusée"));
        return false;
    }

    if (!waitUntil([this] { return m_ctx.output->view() && m_ctx.output->view()->isExposed(); }, 5000)) {
        details->insert(QStringLiteral("error"), QStringLiteral("la fenêtre de sortie n'a jamais été exposée"));
        return false;
    }
    // On attend que le contrôleur ait vérifié le placement (le plein écran
    // système de macOS s'installe avec une animation).
    pump(mode == QLatin1String("native") ? 3000 : 900);

    QQuickView *view = m_ctx.output->view();
    QScreen *screen = m_ctx.screens->screenById(id);
    if (!view && !m_ctx.output->isActive() && !m_ctx.output->lastError().isEmpty()) {
        // Le contrôleur a refermé la sortie plutôt que de la laisser sur un autre écran.
        details->insert(QStringLiteral("refusedSafely"), true);
        details->insert(QStringLiteral("error"), m_ctx.output->lastError());
        return false;
    }
    if (!view || !screen) {
        details->insert(QStringLiteral("error"), QStringLiteral("fenêtre ou écran disparu pendant l'ouverture"));
        return false;
    }

    details->insert(QStringLiteral("screen"), screen->name());
    details->insert(QStringLiteral("mode"), mode);
    details->insert(QStringLiteral("windowGeometry"), rectText(view->geometry()));
    details->insert(QStringLiteral("screenGeometry"), rectText(screen->geometry()));
    details->insert(QStringLiteral("windowScreen"), view->screen() ? view->screen()->name() : QString());
    details->insert(QStringLiteral("visibility"), visibilityText(view->visibility()));
    details->insert(QStringLiteral("nativeWindowLevel"), int(native::windowLevel(view)));
    return true;
}

void SelfTest::run()
{
    QDir().mkpath(m_options.outputDir);
    out() << "Autotest Lyne Studio — résultats dans " << m_options.outputDir << '\n' << Qt::flush;

    stepEnvironment();
    stepMainWindow();
    stepOutputModeList();
    stepWindowedOutput();
    stepNavigation();
    stepBlackAndSafety();
    stepPattern();
    stepMedia();
    stepMissingMedia();
    m_ctx.output->close();
    pump(300);
    stepControlServer();
    stepSerialPorts();
    stepObs();
    stepFullscreen();
    stepMisplacedOutput();
    stepHotplug();

    m_ctx.output->close();
    pump(300);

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
        { QStringLiteral("application"), QCoreApplication::applicationName() },
        { QStringLiteral("version"), QCoreApplication::applicationVersion() },
        { QStringLiteral("total"), m_steps.size() },
        { QStringLiteral("failures"), m_failures },
        { QStringLiteral("steps"), m_steps },
        { QStringLiteral("journal"), journal },
    };

    QFile file(QDir(m_options.outputDir).filePath(QStringLiteral("rapport.json")));
    if (file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        file.write(QJsonDocument(report).toJson(QJsonDocument::Indented));

    out() << '\n' << m_steps.size() << " essais, " << m_failures << " échec(s). Rapport : " << file.fileName() << '\n'
          << Qt::flush;
    QCoreApplication::exit(m_failures == 0 ? 0 : 1);
}

void SelfTest::stepEnvironment()
{
    QJsonArray screens;
    const auto infos = m_ctx.screens->screens();
    for (const ScreenInfo &info : infos) {
        screens.append(QJsonObject {
            { QStringLiteral("name"), info.name },
            { QStringLiteral("manufacturer"), info.manufacturer },
            { QStringLiteral("model"), info.model },
            { QStringLiteral("serialNumber"), info.serialNumber },
            { QStringLiteral("resolution"), info.resolutionText() },
            { QStringLiteral("geometry"), rectText(info.geometry) },
            { QStringLiteral("primary"), info.primary },
        });
    }

    record(QStringLiteral("Environnement et détection des écrans"), !infos.isEmpty(), {
        { QStringLiteral("system"), QSysInfo::prettyProductName() },
        { QStringLiteral("kernel"), QSysInfo::kernelVersion() },
        { QStringLiteral("cpuArchitecture"), QSysInfo::currentCpuArchitecture() },
        { QStringLiteral("qtVersion"), QString::fromLatin1(qVersion()) },
        { QStringLiteral("screens"), screens },
        { QStringLiteral("mediaCapabilities"), m_ctx.capabilities->toJson() },
    });
}

void SelfTest::stepMainWindow()
{
    pump(700);
    QJsonObject details;
    const bool ok = grab(m_ctx.mainWindow, QStringLiteral("00-regie.png"), &details)
        && details.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold;
    record(QStringLiteral("Fenêtre de régie chargée et rendue"), ok, details);
}

void SelfTest::showTab(int index)
{
    if (QObject *tabs = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("sideTabs")))
        tabs->setProperty("currentIndex", index);
    pump(350);
}

void SelfTest::stepOutputModeList()
{
    // La liste des modes de sortie n'est construite qu'à l'ouverture : on
    // l'ouvre réellement, on vérifie ses entrées et on la capture.
    QJsonObject details;
    QObject *box = m_ctx.mainWindow->findChild<QObject *>(QStringLiteral("outputModeBox"));
    QObject *popup = box ? box->property("popup").value<QObject *>() : nullptr;
    bool ok = box && popup && box->property("count").toInt() == 3;

    if (ok) {
        QMetaObject::invokeMethod(popup, "open");
        pump(450);
        ok = popup->property("opened").toBool() && grab(m_ctx.mainWindow, QStringLiteral("00b-liste-des-modes.png"), &details);
        QMetaObject::invokeMethod(popup, "close");
        pump(250);

        QStringList values;
        for (int i = 0; i < 3; ++i) {
            box->setProperty("currentIndex", i);
            values << box->property("currentValue").toString();
        }
        box->setProperty("currentIndex", 0);
        details.insert(QStringLiteral("modes"), QJsonArray::fromStringList(values));
        ok = ok && values == QStringList { QStringLiteral("windowed"), QStringLiteral("borderless"), QStringLiteral("native") };
    }
    record(QStringLiteral("Liste des modes de sortie ouverte et cohérente"), ok, details);
}

void SelfTest::stepWindowedOutput()
{
    m_ctx.live->setContentMode(QStringLiteral("slide"));
    m_ctx.live->goTo(0);

    QJsonObject details;
    bool ok = openOutput(QStringLiteral("windowed"), &details);
    ok = ok && grab(m_ctx.output->view(), QStringLiteral("01-sortie-diapositive.png"), &details)
        && details.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold;
    details.insert(QStringLiteral("slideTitle"), m_ctx.live->slideTitle());
    record(QStringLiteral("Sortie ouverte sur l'écran choisi, diapositive affichée"), ok, details);
}

void SelfTest::stepNavigation()
{
    QJsonObject details;
    m_ctx.live->goTo(0);

    const bool refusedAtStart = !m_ctx.live->previous();
    const bool advanced = m_ctx.live->next() && m_ctx.live->slideIndex() == 1;
    pump(250);
    const bool captured = grab(m_ctx.output->view(), QStringLiteral("02-diapositive-suivante.png"), &details);
    const bool returned = m_ctx.live->previous() && m_ctx.live->slideIndex() == 0;

    details.insert(QStringLiteral("previousRefusedAtStart"), refusedAtStart);
    details.insert(QStringLiteral("advanced"), advanced);
    details.insert(QStringLiteral("returned"), returned);
    record(QStringLiteral("Diapositive suivante puis retour en arrière"), refusedAtStart && advanced && captured && returned, details);
}

void SelfTest::stepBlackAndSafety()
{
    m_ctx.live->goTo(1);
    pump(200);

    QJsonObject black;
    m_ctx.live->setBlack(true);
    pump(300);
    bool blackOk = grab(m_ctx.output->view(), QStringLiteral("03-noir.png"), &black)
        && black.value(QStringLiteral("maxChannel")).toInt() <= kBlackThreshold;
    black.insert(QStringLiteral("slideIndexDuringBlack"), m_ctx.live->slideIndex());

    QJsonObject restored;
    m_ctx.live->setBlack(false);
    pump(300);
    const bool restoredOk = grab(m_ctx.output->view(), QStringLiteral("03b-apres-noir.png"), &restored)
        && restored.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold
        && m_ctx.live->slideIndex() == 1;
    black.insert(QStringLiteral("restored"), restored);
    record(QStringLiteral("Écran noir immédiat puis contenu précédent restauré"), blackOk && restoredOk, black);

    QJsonObject safety;
    m_ctx.live->setSafety(true);
    pump(300);
    const bool safetyOk = grab(m_ctx.output->view(), QStringLiteral("04-securite.png"), &safety)
        && safety.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold
        && m_ctx.live->slideIndex() == 1;
    m_ctx.live->setSafety(false);
    safety.insert(QStringLiteral("slideIndexAfter"), m_ctx.live->slideIndex());
    record(QStringLiteral("Diapositive de sécurité sans perte de l'état"), safetyOk, safety);
}

void SelfTest::stepPattern()
{
    QJsonObject details;
    m_ctx.live->setContentMode(QStringLiteral("pattern"));
    pump(350);
    const bool ok = grab(m_ctx.output->view(), QStringLiteral("05-mire.png"), &details)
        && details.value(QStringLiteral("maxChannel")).toInt() > 150;
    m_ctx.live->setContentMode(QStringLiteral("slide"));
    record(QStringLiteral("Mire de test affichée sur la sortie"), ok, details);
}

void SelfTest::stepMedia()
{
    for (const QString &path : std::as_const(m_options.playableMedia)) {
        const QFileInfo info(path);
        const QUrl url = QUrl::fromLocalFile(info.absoluteFilePath());
        const MediaProbeResult probe = MediaProbe::probeBlocking(url);

        QJsonObject details { { QStringLiteral("probe"), probe.toJson() } };
        bool ok = probe.ok;

        if (probe.ok && probe.kind == QLatin1String("video")) {
            // Les clips d'essai sont courts : la boucle évite qu'ils se
            // terminent pendant les mesures.
            m_ctx.media->setLooping(true);
            m_ctx.media->load(url);
            ok = waitUntil([this] { return m_ctx.media->isLoaded() || !m_ctx.media->error().isEmpty(); }, 6000)
                && m_ctx.media->isLoaded();
            m_ctx.live->setContentMode(QStringLiteral("video"));
            ok = ok && m_ctx.media->play();
            const bool frames = waitUntil([this] { return m_ctx.media->framesDelivered() >= 10; }, 8000);

            // Cadence réellement livrée aux vues pendant une courte fenêtre.
            QElapsedTimer window;
            window.start();
            const qint64 framesAtStart = m_ctx.media->framesDelivered();
            pump(600);
            const double deliveredFps = (m_ctx.media->framesDelivered() - framesAtStart) * 1000.0 / qMax<qint64>(1, window.elapsed());
            details.insert(QStringLiteral("deliveredFps"), qRound(deliveredFps * 10.0) / 10.0);

            QJsonObject capture;
            const bool captured = grab(m_ctx.output->view(), QStringLiteral("06-video-%1.png").arg(info.completeBaseName()), &capture)
                && capture.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold;
            QJsonObject desk;
            grab(m_ctx.mainWindow, QStringLiteral("06-regie-%1.png").arg(info.completeBaseName()), &desk);

            m_ctx.media->pause();
            pump(150);
            const bool paused = m_ctx.media->stateName() == QLatin1String("paused");

            // Reprise après un arrêt demandé par l'opérateur.
            m_ctx.media->stop();
            pump(150);
            qint64 mark = m_ctx.media->framesDelivered();
            const bool replayAfterStop = m_ctx.media->play()
                && waitUntil([&] { return m_ctx.media->framesDelivered() >= mark + 5; }, 5000);

            // Fin naturelle du média, puis relecture.
            m_ctx.media->setLooping(false);
            m_ctx.media->seek(qMax<qint64>(0, m_ctx.media->duration() - 500));
            const bool ended = waitUntil([this] { return m_ctx.media->stateName() == QLatin1String("stopped"); }, 6000);
            mark = m_ctx.media->framesDelivered();
            const bool replayAfterEnd = ended && m_ctx.media->play()
                && waitUntil([&] { return m_ctx.media->framesDelivered() >= mark + 5; }, 5000);
            m_ctx.media->stop();

            details.insert(QStringLiteral("framesDelivered"), m_ctx.media->framesDelivered());
            details.insert(QStringLiteral("frameInfo"), m_ctx.media->frameInfo());
            details.insert(QStringLiteral("outputCapture"), capture);
            details.insert(QStringLiteral("pauseWorked"), paused);
            details.insert(QStringLiteral("replayAfterStop"), replayAfterStop);
            details.insert(QStringLiteral("naturalEndReached"), ended);
            details.insert(QStringLiteral("replayAfterEnd"), replayAfterEnd);
            ok = ok && frames && captured && paused && replayAfterStop && replayAfterEnd;
        }

        record(QStringLiteral("Média lisible : %1").arg(info.fileName()), ok, details);
    }

    for (const QString &path : std::as_const(m_options.rejectedMedia)) {
        const QFileInfo info(path);
        const QUrl url = QUrl::fromLocalFile(info.absoluteFilePath());
        const MediaProbeResult probe = MediaProbe::probeBlocking(url);

        // Le fichier doit être refusé avec un motif, et l'application rester debout.
        m_ctx.media->load(url);
        waitUntil([this] { return !m_ctx.media->error().isEmpty() || m_ctx.media->isLoaded(); }, 4000);

        QJsonObject details {
            { QStringLiteral("probe"), probe.toJson() },
            { QStringLiteral("engineError"), m_ctx.media->error() },
            { QStringLiteral("engineLoaded"), m_ctx.media->isLoaded() },
        };
        record(QStringLiteral("Média refusé proprement : %1").arg(info.fileName()), !probe.ok && !probe.error.isEmpty(), details);
    }

    m_ctx.media->unload();
    m_ctx.live->setContentMode(QStringLiteral("slide"));
}

void SelfTest::stepMissingMedia()
{
    m_ctx.media->load(QUrl::fromLocalFile(QStringLiteral("/chemin/inexistant/media-absent.mp4")));
    pump(200);
    const bool playRefused = !m_ctx.media->play();
    const QJsonObject details {
        { QStringLiteral("engineError"), m_ctx.media->error() },
        { QStringLiteral("playRefused"), playRefused },
    };
    const bool ok = !m_ctx.media->error().isEmpty() && !m_ctx.media->isLoaded() && playRefused;
    m_ctx.media->unload();
    record(QStringLiteral("Média manquant signalé sans fermer l'application"), ok, details);
}

void SelfTest::stepControlServer()
{
    QJsonObject details;
    m_ctx.live->setContentMode(QStringLiteral("slide"));
    m_ctx.live->goTo(0);

    if (!m_ctx.control->start(0, false)) {
        details.insert(QStringLiteral("error"), m_ctx.control->errorText());
        record(QStringLiteral("Serveur de contrôle local : jumelage et commandes"), false, details);
        return;
    }
    details.insert(QStringLiteral("address"), m_ctx.control->address());

    QList<QJsonObject> received;
    QWebSocket socket;
    connect(&socket, &QWebSocket::textMessageReceived, this, [&received](const QString &text) {
        received.append(QJsonDocument::fromJson(text.toUtf8()).object());
    });
    socket.open(QUrl(m_ctx.control->address()));

    // Envoie un message et renvoie la première réponse qui n'est pas une
    // diffusion d'état.
    const auto request = [&](const QJsonObject &message) {
        const qsizetype from = received.size();
        socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
        QJsonObject reply;
        waitUntil([&] {
            for (qsizetype i = from; i < received.size(); ++i) {
                if (received.at(i).value(QStringLiteral("type")).toString() != QLatin1String("state")) {
                    reply = received.at(i);
                    return true;
                }
            }
            return false;
        }, 3000);
        return reply;
    };
    const auto errorCode = [](const QJsonObject &reply) {
        return reply.value(QStringLiteral("error")).toObject().value(QStringLiteral("code")).toString();
    };

    const bool hello = waitUntil([&] { return !received.isEmpty(); }, 3000)
        && received.constFirst().value(QStringLiteral("type")).toString() == QLatin1String("hello");

    // 1. Aucune commande sans jumelage.
    const QJsonObject unpaired = request({ { QStringLiteral("type"), QStringLiteral("command") },
                                           { QStringLiteral("id"), QStringLiteral("a") },
                                           { QStringLiteral("name"), QStringLiteral("slide.next") } });
    const bool refusedUnpaired = !unpaired.value(QStringLiteral("ok")).toBool(true)
        && errorCode(unpaired) == QLatin1String("not_paired") && m_ctx.live->slideIndex() == 0;

    // 2. Mauvais code refusé.
    const QString wrongCode = m_ctx.control->pairingCode() == QLatin1String("000000") ? QStringLiteral("111111")
                                                                                       : QStringLiteral("000000");
    const QJsonObject wrong = request({ { QStringLiteral("type"), QStringLiteral("pair") },
                                        { QStringLiteral("code"), wrongCode },
                                        { QStringLiteral("name"), QStringLiteral("Autotest") } });
    const bool refusedWrongCode = errorCode(wrong) == QLatin1String("pairing_failed");

    // 3. Bon code accepté.
    const QJsonObject paired = request({ { QStringLiteral("type"), QStringLiteral("pair") },
                                         { QStringLiteral("code"), m_ctx.control->pairingCode() },
                                         { QStringLiteral("name"), QStringLiteral("Autotest") } });
    const bool pairedOk = paired.value(QStringLiteral("type")).toString() == QLatin1String("paired")
        && !paired.value(QStringLiteral("token")).toString().isEmpty();

    // 4. Commande exécutée et reflétée dans l'état du direct.
    const QJsonObject next = request({ { QStringLiteral("type"), QStringLiteral("command") },
                                       { QStringLiteral("id"), QStringLiteral("b") },
                                       { QStringLiteral("name"), QStringLiteral("slide.next") } });
    const bool commandOk = next.value(QStringLiteral("ok")).toBool() && m_ctx.live->slideIndex() == 1
        && next.value(QStringLiteral("state")).toObject().value(QStringLiteral("slideIndex")).toInt() == 1;

    // 5. Refus honnête : revenir deux fois en arrière depuis la diapositive 2.
    request({ { QStringLiteral("type"), QStringLiteral("command") }, { QStringLiteral("id"), QStringLiteral("c") },
              { QStringLiteral("name"), QStringLiteral("slide.previous") } });
    const QJsonObject atStart = request({ { QStringLiteral("type"), QStringLiteral("command") },
                                          { QStringLiteral("id"), QStringLiteral("d") },
                                          { QStringLiteral("name"), QStringLiteral("slide.previous") } });
    const bool honestRefusal = !atStart.value(QStringLiteral("ok")).toBool(true) && errorCode(atStart) == QLatin1String("at_start");

    // Capture du panneau Contrôle avec une télécommande jumelée.
    showTab(2);
    QJsonObject panel;
    grab(m_ctx.mainWindow, QStringLiteral("09-onglet-controle.png"), &panel);

    // 6. Révocation : la télécommande est déconnectée.
    m_ctx.control->revokeAll();
    const bool revoked = waitUntil([&] { return socket.state() == QAbstractSocket::UnconnectedState; }, 3000);

    m_ctx.control->stop();

    details.insert(QStringLiteral("hello"), hello);
    details.insert(QStringLiteral("commandRefusedBeforePairing"), refusedUnpaired);
    details.insert(QStringLiteral("wrongCodeRefused"), refusedWrongCode);
    details.insert(QStringLiteral("paired"), pairedOk);
    details.insert(QStringLiteral("commandExecutedAndReflected"), commandOk);
    details.insert(QStringLiteral("refusalReportedAtStart"), honestRefusal);
    details.insert(QStringLiteral("sessionRevoked"), revoked);
    record(QStringLiteral("Serveur de contrôle local : jumelage et commandes"),
           hello && refusedUnpaired && refusedWrongCode && pairedOk && commandOk && honestRefusal && revoked, details);
}

void SelfTest::stepSerialPorts()
{
    m_ctx.serialPorts->refresh();
    showTab(1);
    QJsonObject panel;
    grab(m_ctx.mainWindow, QStringLiteral("09-onglet-ports-serie.png"), &panel);
    record(QStringLiteral("Détection des ports série"), true, {
        { QStringLiteral("count"), m_ctx.serialPorts->count() },
        { QStringLiteral("ports"), m_ctx.serialPorts->toJson() },
    });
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
        waitUntil([this] { return m_ctx.obs->isStreamKnown() && m_ctx.obs->isRecordKnown() && !m_ctx.obs->scenes().isEmpty(); }, 4000);

    const bool ok = m_ctx.obs->isConnected() && m_ctx.obs->isStreamKnown();
    const QJsonObject details = m_ctx.obs->diagnostics();
    showTab(3);
    QJsonObject panel;
    grab(m_ctx.mainWindow, QStringLiteral("09-onglet-obs.png"), &panel);
    m_ctx.obs->disconnectDevice();
    showTab(0);
    record(QStringLiteral("Connexion OBS WebSocket et lecture d'état"), ok, details);
}

void SelfTest::stepFullscreen()
{
    if (!m_options.fullscreen)
        return;

    m_ctx.live->setContentMode(QStringLiteral("pattern"));

    for (const QString &mode : { QStringLiteral("borderless"), QStringLiteral("native") }) {
        QJsonObject details;
        bool ok = openOutput(mode, &details);
        if (ok) {
            QQuickView *view = m_ctx.output->view();
            QScreen *screen = m_ctx.screens->screenById(targetScreenId());
            const bool onTarget = view->screen() == screen;
            const bool covers = view->geometry().contains(screen->geometry());
            const bool fullscreenState = view->visibility() == QWindow::FullScreen;
            details.insert(QStringLiteral("onTargetScreen"), onTarget);
            details.insert(QStringLiteral("coversScreen"), covers);
            ok = onTarget && (mode == QLatin1String("native") ? fullscreenState : covers);
            ok = grab(view, QStringLiteral("07-plein-ecran-%1.png").arg(mode), &details) && ok;
            details.insert(QStringLiteral("outcome"), QStringLiteral("placée sur l'écran cible"));
        } else if (mode == QLatin1String("native") && details.value(QStringLiteral("refusedSafely")).toBool()) {
            // Le plein écran système dépend du bon vouloir de macOS. Ce qui est
            // exigé : soit la sortie est sur le bon écran, soit elle est
            // refermée et l'erreur est dite — jamais une sortie au mauvais endroit.
            ok = true;
            details.insert(QStringLiteral("outcome"), QStringLiteral("mal placée par le système, refermée par sécurité"));
        }
        m_ctx.output->close();
        pump(mode == QLatin1String("native") ? 1800 : 500);
        record(mode == QLatin1String("native")
                   ? QStringLiteral("Plein écran système : bon écran, ou refus sûr")
                   : QStringLiteral("Plein écran sans bordure sur l'écran cible"),
               ok, details);
    }

    m_ctx.live->setContentMode(QStringLiteral("slide"));
}

void SelfTest::stepMisplacedOutput()
{
    // Simule l'erreur de placement constatée avec le plein écran système : on
    // déplace nous-mêmes la fenêtre de sortie vers un autre écran juste après
    // l'ouverture, puis on regarde ce que fait le contrôleur.
    if (!m_options.fullscreen)
        return;

    const QString targetId = targetScreenId();
    QScreen *target = m_ctx.screens->screenById(targetId);
    QScreen *other = nullptr;
    const auto screens = m_ctx.screens->screens();
    for (const ScreenInfo &info : screens) {
        if (info.id != targetId)
            other = m_ctx.screens->screenById(info.id);
    }
    if (!target || !other)
        return;  // il faut deux écrans pour cet essai

    const QRect elsewhere(other->geometry().topLeft() + QPoint(120, 120), QSize(640, 360));
    m_ctx.live->setContentMode(QStringLiteral("pattern"));

    // 1. Sans bordure : le contrôleur doit remettre la sortie à sa place.
    {
        QJsonObject details;
        bool ok = m_ctx.output->open(targetId, QStringLiteral("borderless")) && m_ctx.output->view();
        if (ok) {
            m_ctx.output->view()->setScreen(other);
            m_ctx.output->view()->setGeometry(elsewhere);
            pump(1500);
            QQuickView *view = m_ctx.output->view();
            ok = view && m_ctx.output->isActive() && view->screen() == target
                && view->geometry().contains(target->geometry());
            details.insert(QStringLiteral("stillActive"), m_ctx.output->isActive());
            details.insert(QStringLiteral("windowScreen"), view && view->screen() ? view->screen()->name() : QString());
            details.insert(QStringLiteral("windowGeometry"), view ? rectText(view->geometry()) : QString());
        }
        m_ctx.output->close();
        pump(500);
        record(QStringLiteral("Sortie sans bordure déplacée par erreur : remise sur l'écran cible"), ok, details);
    }

    // 2. Plein écran système parti sur le mauvais écran : refus sûr.
    {
        QJsonObject details;
        bool ok = m_ctx.output->open(targetId, QStringLiteral("native")) && m_ctx.output->view();
        if (ok) {
            m_ctx.output->view()->setScreen(other);
            m_ctx.output->view()->setGeometry(elsewhere);
            const bool closed = waitUntil([this] { return !m_ctx.output->isActive(); }, 7000);
            pump(1800);  // fin de l'animation de sortie du plein écran
            ok = closed && m_ctx.output->view() == nullptr && !m_ctx.output->lastError().isEmpty();
            details.insert(QStringLiteral("closedByController"), closed);
            details.insert(QStringLiteral("reportedError"), m_ctx.output->lastError());
        }
        m_ctx.output->close();
        pump(500);
        record(QStringLiteral("Plein écran système sur le mauvais écran : sortie refermée et erreur dite"), ok, details);
    }

    m_ctx.live->setContentMode(QStringLiteral("slide"));
}

void SelfTest::stepHotplug()
{
    if (m_options.hotplugSeconds <= 0)
        return;

    const QString name = QStringLiteral("Écran débranché puis rebranché : service conservé, sortie rétablie");
    QJsonObject details;

    m_ctx.live->setContentMode(QStringLiteral("slide"));
    m_ctx.live->goTo(2);
    const int slideBefore = m_ctx.live->slideIndex();

    if (!openOutput(QStringLiteral("borderless"), &details)) {
        record(name, false, details);
        return;
    }
    const QString targetName = m_ctx.output->targetScreenName();

    QElapsedTimer clock;
    clock.start();
    const int budget = m_options.hotplugSeconds * 1000;

    out() << "HOTPLUG: sortie ouverte sur \"" << targetName << "\" — débranchez l'écran maintenant\n" << Qt::flush;
    const bool lost = waitUntil([this] { return m_ctx.output->isTargetLost(); }, budget);
    details.insert(QStringLiteral("lostDetected"), lost);
    details.insert(QStringLiteral("lostAfterMs"), lost ? clock.elapsed() : -1);
    details.insert(QStringLiteral("windowRemovedWhenLost"), m_ctx.output->view() == nullptr);
    details.insert(QStringLiteral("slideIndexWhenLost"), m_ctx.live->slideIndex());

    bool restored = false;
    QJsonObject capture;
    if (lost) {
        // La régie reste utilisable pendant la coupure.
        QJsonObject desk;
        pump(400);
        grab(m_ctx.mainWindow, QStringLiteral("08-regie-ecran-perdu.png"), &desk);

        out() << "HOTPLUG: perte détectée — rebranchez l'écran maintenant\n" << Qt::flush;
        restored = waitUntil([this] {
            return m_ctx.output->isActive() && m_ctx.output->view() && m_ctx.output->view()->isExposed();
        }, qMax(1000, budget - int(clock.elapsed())));
        details.insert(QStringLiteral("restoredAfterMs"), restored ? clock.elapsed() : -1);

        if (restored) {
            pump(900);
            QQuickView *view = m_ctx.output->view();
            details.insert(QStringLiteral("restoredOnScreen"), view && view->screen() ? view->screen()->name() : QString());
            details.insert(QStringLiteral("restoredGeometry"), view ? rectText(view->geometry()) : QString());
            grab(view, QStringLiteral("08-apres-reconnexion.png"), &capture);
            details.insert(QStringLiteral("captureAfterRestore"), capture);
            out() << "HOTPLUG: sortie rétablie\n" << Qt::flush;
        }
    }

    const bool statePreserved = m_ctx.live->slideIndex() == slideBefore;
    details.insert(QStringLiteral("restored"), restored);
    details.insert(QStringLiteral("liveStatePreserved"), statePreserved);
    const bool contentBack = capture.value(QStringLiteral("maxChannel")).toInt() > kContentThreshold;

    record(name, lost && restored && statePreserved && contentBack, details);
}

} // namespace lyne
