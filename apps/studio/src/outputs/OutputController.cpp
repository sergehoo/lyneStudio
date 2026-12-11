#include "outputs/OutputController.h"

#include "core/Journal.h"
#include "outputs/NativeWindowTools.h"
#include "outputs/OutputTap.h"
#include "outputs/ScreenManager.h"

#include <QQmlEngine>
#include <QQmlError>
#include <QQuickView>
#include <QScreen>
#include <QSurfaceFormat>
#include <QTimer>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("sortie");
const QString kQmlModule = QStringLiteral("Lyne.Studio");

// Délai laissé au système pour stabiliser la géométrie d'un écran qui vient
// d'être rebranché avant d'y rouvrir la sortie.
constexpr int kRestoreDelayMs = 400;
constexpr int kIdentifyDurationMs = 3000;

// Le plein écran système s'obtient en deux temps : la fenêtre est d'abord
// affichée sur l'écran visé, puis basculée en plein écran. Demandé d'un seul
// coup, macOS choisit parfois un autre écran (constaté en Phase 0).
constexpr int kNativeFullscreenDelayMs = 300;

// Délai avant de contrôler que la sortie est bien là où on l'a demandée.
constexpr int kBorderlessCheckMs = 400;
constexpr int kNativeCheckMs = 2200;  // laisse finir l'animation du système

// Sans première image au bout de ce délai, la sortie reste « en cours d'ouverture » et on le signale.
constexpr int kFirstFrameWarnMs = 4000;
} // namespace

OutputController::OutputController(QQmlEngine *engine, ScreenManager *screens, const QString &role,
                                   const QString &viewName, const QString &label, QObject *parent)
    : QObject(parent)
    , m_engine(engine)
    , m_screens(screens)
    , m_role(role)
    , m_viewName(viewName)
    , m_label(label)
{
    m_tap = new OutputTap(this);
    connect(m_screens, &ScreenManager::screenConnected, this, &OutputController::onScreenConnected);
    connect(m_screens, &ScreenManager::screenDisconnected, this, &OutputController::onScreenDisconnected);
    connect(m_screens, &ScreenManager::screenGeometryChanged, this, &OutputController::onScreenGeometryChanged);
}

OutputController::~OutputController()
{
    destroyView();
    for (const auto &overlay : std::as_const(m_identifyOverlays))
        delete overlay.data();
}

QQuickView *OutputController::view() const
{
    return m_view;
}

void OutputController::setControlWindow(QWindow *window)
{
    m_controlWindow = window;
}

QString OutputController::keyOf(Mode mode)
{
    switch (mode) {
    case Mode::Windowed:
        return QStringLiteral("windowed");
    case Mode::Borderless:
        return QStringLiteral("borderless");
    case Mode::NativeFullscreen:
        return QStringLiteral("native");
    }
    return QStringLiteral("windowed");
}

bool OutputController::modeFromKey(const QString &key, Mode *mode)
{
    if (key == QLatin1String("windowed"))
        *mode = Mode::Windowed;
    else if (key == QLatin1String("borderless"))
        *mode = Mode::Borderless;
    else if (key == QLatin1String("native"))
        *mode = Mode::NativeFullscreen;
    else
        return false;
    return true;
}

QString OutputController::modeLabel() const
{
    switch (m_mode) {
    case Mode::Windowed:
        return tr("fenêtre de test");
    case Mode::Borderless:
        return tr("plein écran sans bordure");
    case Mode::NativeFullscreen:
        return tr("plein écran système");
    }
    return {};
}

QString OutputController::stateKey() const
{
    switch (m_routing.state()) {
    case OutputRouting::State::Idle:
        return QStringLiteral("closed");
    case OutputRouting::State::TargetLost:
        return QStringLiteral("lost");
    case OutputRouting::State::Active:
        break;
    }
    return isShowing() ? QStringLiteral("showing") : QStringLiteral("opening");
}

QString OutputController::statusText() const
{
    switch (m_routing.state()) {
    case OutputRouting::State::Idle:
        return m_lastError.isEmpty() ? tr("%1 : fermée").arg(m_label) : m_lastError;
    case OutputRouting::State::Active:
        if (!isShowing())
            return tr("%1 : ouverture sur « %2 » (%3)…").arg(m_label, m_targetName, modeLabel());
        return tr("%1 sur « %2 » (%3)").arg(m_label, m_targetName, modeLabel());
    case OutputRouting::State::TargetLost:
        return tr("%1 : écran « %2 » déconnecté, en attente de reconnexion").arg(m_label, m_targetName);
    }
    return {};
}

bool OutputController::wouldCoverControlScreen(const QString &screenId, const QString &modeKey) const
{
    Mode mode = Mode::Windowed;
    if (!modeFromKey(modeKey, &mode) || mode == Mode::Windowed || !m_controlWindow)
        return false;
    QScreen *screen = m_screens->screenById(screenId);
    return screen && m_controlWindow->screen() == screen;
}

bool OutputController::open(const QString &screenId, const QString &modeKey)
{
    Mode mode = Mode::Windowed;
    if (!modeFromKey(modeKey, &mode)) {
        logError(kCategory, tr("Mode de sortie inconnu : « %1 »").arg(modeKey));
        return false;
    }

    if (m_routing.requestOpen(screenId, m_screens->screenIds()) != OutputRouting::Action::Show) {
        logError(kCategory, tr("Impossible d'ouvrir la sortie : l'écran demandé n'est plus disponible."));
        return false;
    }

    m_mode = mode;
    m_targetName = m_screens->nameOf(screenId);
    m_lastError.clear();

    if (!showOnTarget()) {
        m_routing.requestClose();
        destroyView();
        m_targetName.clear();
        m_coversControl = false;
        emit stateChanged();
        return false;
    }

    logInfo(kCategory, tr("%1 ouverte sur « %2 » (%3)").arg(m_label, m_targetName, modeLabel()));
    emit stateChanged();
    return true;
}

void OutputController::close()
{
    const bool wasRequested = m_routing.state() != OutputRouting::State::Idle;
    const QString name = m_targetName;

    m_routing.requestClose();
    destroyView();
    m_targetName.clear();
    m_lastError.clear();
    m_coversControl = false;

    if (wasRequested)
        logInfo(kCategory, tr("%1 fermée (« %2 »)").arg(m_label, name));
    emit stateChanged();
}

void OutputController::schedulePlacementCheck()
{
    if (m_mode == Mode::Windowed)
        return;

    const quint64 generation = ++m_placementGeneration;
    const int delay = (m_mode == Mode::NativeFullscreen) ? kNativeCheckMs : kBorderlessCheckMs;
    QTimer::singleShot(delay, this, [this, generation] {
        if (generation == m_placementGeneration)
            verifyPlacement();
    });
}

void OutputController::verifyPlacement()
{
    if (!m_view || !isActive())
        return;

    QScreen *screen = m_screens->screenById(m_routing.targetId());
    if (!screen)
        return;  // la disparition de l'écran est traitée par onScreenDisconnected

    const bool onTarget = m_view->screen() == screen;
    const bool covers = (m_mode == Mode::NativeFullscreen) ? m_view->visibility() == QWindow::FullScreen
                                                           : m_view->geometry().contains(screen->geometry());
    if (onTarget && covers) {
        if (!m_placementOk) {
            m_placementOk = true;
            if (isShowing())
                logInfo(kCategory, tr("%1 : affichage confirmé sur « %2 ».").arg(m_label, m_targetName));
            emit stateChanged();
        }
        return;
    }

    // Sans bordure : une seconde tentative de placement avant de renoncer.
    if (m_mode == Mode::Borderless && !m_placementRetried) {
        m_placementRetried = true;
        logWarning(kCategory, tr("Sortie mal placée sur « %1 » : nouvel essai de placement.").arg(m_targetName));
        m_view->setScreen(screen);
        m_view->setGeometry(screen->geometry());
        native::elevateToPresentationLevel(m_view);
        schedulePlacementCheck();
        return;
    }

    // Mieux vaut pas de sortie qu'une sortie sur le mauvais écran.
    const QString name = m_targetName;
    const QString actual = m_view->screen() ? m_view->screen()->name() : tr("écran inconnu");
    m_lastError = tr("Sortie refermée par sécurité : demandée sur « %1 » (%2), le système l'a affichée sur « %3 ».%4")
                      .arg(name, modeLabel(), actual,
                           m_mode == Mode::NativeFullscreen ? tr(" Utilisez le plein écran sans bordure.") : QString());
    logError(kCategory, m_lastError);

    m_routing.requestClose();
    destroyView();
    m_targetName.clear();
    m_coversControl = false;
    emit stateChanged();
    emit placementRefused(name);
}

bool OutputController::showOnTarget()
{
    QScreen *screen = m_screens->screenById(m_routing.targetId());
    if (!screen) {
        logError(kCategory, tr("Écran cible introuvable au moment de l'affichage."));
        return false;
    }

    destroyView();

    auto *view = new QQuickView(m_engine, nullptr);
    view->setObjectName(QStringLiteral("lyneOutput-") + m_role);
    view->setInitialProperties({ { QStringLiteral("controller"), QVariant::fromValue<QObject *>(this) } });
    view->setColor(Qt::black);
    view->setResizeMode(QQuickView::SizeRootObjectToView);
    view->loadFromModule(kQmlModule, m_viewName);

    if (view->status() != QQuickView::Ready) {
        const auto errors = view->errors();
        for (const QQmlError &error : errors)
            logError(kCategory, tr("Chargement de la sortie : %1").arg(error.toString()));
        if (errors.isEmpty())
            logError(kCategory, tr("La vue de sortie n'a pas pu être chargée."));
        delete view;
        return false;
    }

    m_view = view;
    m_tap->attach(view);
    m_coversControl = (m_mode != Mode::Windowed && m_controlWindow && m_controlWindow->screen() == screen);

    // La confirmation vient du moteur de rendu : tant que la fenêtre n'a pas présenté une première image, la
    // sortie n'est qu'« en cours d'ouverture ». Le signal part du fil de rendu ; il est traité ici, sur le fil principal.
    m_frameShown = false;
    m_placementOk = (m_mode == Mode::Windowed);
    const quint64 generation = ++m_viewGeneration;
    disconnect(m_frameConnection);
    m_frameConnection = connect(view, &QQuickWindow::frameSwapped, this, [this, generation] {
        if (generation != m_viewGeneration || m_frameShown || !m_view)
            return;
        disconnect(m_frameConnection);
        m_frameShown = true;
        if (isShowing())
            logInfo(kCategory, tr("%1 : affichage confirmé sur « %2 ».").arg(m_label, m_targetName));
        emit stateChanged();
    }, Qt::QueuedConnection);
    QTimer::singleShot(kFirstFrameWarnMs, this, [this, generation] {
        if (generation == m_viewGeneration && m_view && !m_frameShown)
            logWarning(kCategory, tr("%1 : ouverte sur « %2 », mais aucune image n'a encore été affichée.").arg(m_label, m_targetName));
    });

    // Une fermeture par l'opérateur (bouton de la fenêtre de test, Échap)
    // repasse par close() pour garder l'état cohérent.
    connect(view, &QQuickWindow::closing, this, [this] {
        QMetaObject::invokeMethod(this, &OutputController::close, Qt::QueuedConnection);
    });

    view->setScreen(screen);

    switch (m_mode) {
    case Mode::Windowed: {
        const QSize size(960, 540);
        const QRect available = screen->availableGeometry();
        view->setFlags(Qt::Window);
        view->setTitle(tr("%1 — fenêtre de test").arg(m_label));
        view->setGeometry(QRect(available.center() - QPoint(size.width() / 2, size.height() / 2), size));
        view->show();
        break;
    }
    case Mode::Borderless: {
        Qt::WindowFlags flags = Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint;
        // Sur un écran dédié, la sortie ne doit pas voler le clavier à la
        // régie. Si elle recouvre l'écran de l'opérateur, elle garde le focus
        // pour qu'Échap puisse la fermer.
        if (!m_coversControl)
            flags |= Qt::WindowDoesNotAcceptFocus;
        view->setFlags(flags);
        view->setGeometry(screen->geometry());
        view->show();
        native::elevateToPresentationLevel(view);
        if (m_coversControl)
            view->requestActivate();
        break;
    }
    case Mode::NativeFullscreen:
        view->setFlags(Qt::Window);
        view->setGeometry(screen->geometry());
        view->show();
        QTimer::singleShot(kNativeFullscreenDelayMs, view, [view] { view->showFullScreen(); });
        break;
    }

    m_placementRetried = false;
    schedulePlacementCheck();
    return true;
}

void OutputController::destroyView()
{
    if (!m_view)
        return;

    QQuickView *view = m_view;
    m_view = nullptr;
    // La prise d'image lâche la fenêtre avant qu'elle ne soit masquée.
    m_tap->attach(nullptr);
    ++m_placementGeneration;  // annule tout contrôle de placement en attente
    ++m_viewGeneration;       // et toute confirmation d'image en attente
    disconnect(m_frameConnection);
    m_frameShown = false;
    m_placementOk = false;
    view->disconnect(this);
    view->hide();
    view->deleteLater();
}

void OutputController::onScreenDisconnected(const ScreenInfo &info)
{
    if (m_routing.screenRemoved(info.id) != OutputRouting::Action::Hide)
        return;

    // On retire la fenêtre tout de suite : sans cela le système la déplacerait
    // sur un autre écran, c'est-à-dire sur le poste de l'opérateur.
    destroyView();
    m_coversControl = false;

    logWarning(kCategory,
               tr("%1 : écran « %2 » déconnecté. Le contenu au programme est conservé ; "
                  "la sortie sera rétablie dès que l'écran reviendra.")
                   .arg(m_label, m_targetName));
    emit stateChanged();
    emit targetLostWarning(m_targetName);
}

void OutputController::onScreenConnected(const ScreenInfo &info)
{
    if (m_routing.screenAdded(info.id) != OutputRouting::Action::Restore)
        return;

    emit stateChanged();

    const QString targetId = info.id;
    QTimer::singleShot(kRestoreDelayMs, this, [this, targetId] {
        // L'écran a pu repartir, ou l'opérateur a pu fermer la sortie entre-temps.
        if (m_routing.state() != OutputRouting::State::Active || m_routing.targetId() != targetId || m_view)
            return;

        if (showOnTarget()) {
            logInfo(kCategory, tr("Écran « %1 » reconnecté : %2 rétablie (%3).").arg(m_targetName, m_label, modeLabel()));
            emit targetRestored(m_targetName);
        } else {
            m_routing.screenRemoved(targetId);
            logError(kCategory, tr("Écran « %1 » reconnecté, mais la sortie n'a pas pu être rétablie.").arg(m_targetName));
        }
        emit stateChanged();
    });
}

void OutputController::onScreenGeometryChanged(const QString &id)
{
    if (!m_view || !isActive() || id != m_routing.targetId() || m_mode != Mode::Borderless)
        return;

    if (QScreen *screen = m_screens->screenById(id)) {
        m_view->setGeometry(screen->geometry());
        logInfo(kCategory, tr("Géométrie de l'écran « %1 » modifiée : sortie réajustée.").arg(m_targetName));
    }
}

void OutputController::identifyScreens()
{
    for (const auto &overlay : std::as_const(m_identifyOverlays)) {
        if (overlay)
            overlay->deleteLater();
    }
    m_identifyOverlays.clear();

    int number = 1;
    const auto screens = m_screens->screens();
    for (const ScreenInfo &info : screens) {
        QScreen *screen = m_screens->screenById(info.id);
        if (!screen)
            continue;

        auto *overlay = new QQuickView(m_engine, nullptr);
        QSurfaceFormat format = overlay->format();
        format.setAlphaBufferSize(8);
        overlay->setFormat(format);
        overlay->setColor(Qt::transparent);
        overlay->setFlags(Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                          | Qt::WindowTransparentForInput | Qt::WindowDoesNotAcceptFocus);
        overlay->setResizeMode(QQuickView::SizeRootObjectToView);
        overlay->setInitialProperties({
            { QStringLiteral("number"), number },
            { QStringLiteral("screenName"), info.name },
            { QStringLiteral("resolution"), info.resolutionText() },
            { QStringLiteral("primary"), info.primary },
        });
        overlay->loadFromModule(kQmlModule, QStringLiteral("IdentifyOverlay"));

        const QSize size(460, 250);
        const QRect geometry = screen->geometry();
        overlay->setScreen(screen);
        overlay->setGeometry(QRect(geometry.center() - QPoint(size.width() / 2, size.height() / 2), size));
        overlay->show();
        native::elevateToPresentationLevel(overlay);

        QTimer::singleShot(kIdentifyDurationMs, overlay, &QObject::deleteLater);
        m_identifyOverlays.append(overlay);
        ++number;
    }

    logInfo(kCategory, tr("Identification des écrans affichée sur %n écran(s).", nullptr, int(screens.size())));
}

} // namespace lyne
