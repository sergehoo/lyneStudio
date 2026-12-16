// Phase « interface » de l'autotest : les parcours de la régie menés par de vrais clics.
//
// Les autres phases appellent les mêmes fonctions que les boutons. Celle-ci passe par les boutons
// eux-mêmes : chaque clic est un événement de souris envoyé à la fenêtre, à l'endroit où le contrôle
// est dessiné, et seulement s'il est réellement devant (un bouton caché par un dialogue ne se clique
// pas). Un bouton mal relié, recouvert ou hors de la fenêtre fait donc échouer l'essai. La phase relève
// aussi ce qu'un opérateur verrait de travers : libellés de commandes coupés, commandes grisées qui ne
// disent pas pourquoi.

#include "selftest/SelfTest.h"
#include "media/SourcePool.h"
#include "control/BroadcastHub.h"
#include <QSslConfiguration>
#include <QUrlQuery>
#include <QWebSocket>
#include <QStandardPaths>
#include <QProcess>

#include <QUdpSocket>

#include "media/MediaImporter.h"

#include "app/AirStatus.h"
#include "app/CommandHelp.h"
#include "app/KeyboardHome.h"
#include "app/StudioController.h"
#include "core/Journal.h"
#include "core/ShortcutSettings.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "media/NativeMediaInspector.h"
#include "outputs/OutputController.h"
#include "outputs/OutputTap.h"
#include "outputs/ScreenManager.h"
#include "presentation/LiveSession.h"
#include "presentation/SequencePlayer.h"
#include "presentation/ServiceDocument.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QJSValue>
#include <QQuickItem>
#include <QQuickView>
#include <QQuickWindow>
#include <QKeySequence>
#include <qpa/qwindowsysteminterface.h>

#include <functional>
#include <QStyleHints>
#include <QThread>
#include <QUrl>

#include <functional>

namespace lyne {

namespace {

bool waitFor(const std::function<bool()> &condition, int timeoutMs)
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

void settle(int milliseconds = 120)
{
    waitFor([] { return false; }, milliseconds);
}

quint64 now()
{
    static QElapsedTimer clock;
    if (!clock.isValid())
        clock.start();
    return quint64(clock.elapsed()) + 1000;
}

bool isButton(const QQuickItem *item)
{
    return item->inherits("QQuickAbstractButton");
}

// Tout ce qui est dessiné sous `root`, dans l'arbre visuel (lignes de liste et dialogues compris).
void collect(QQuickItem *root, QList<QQuickItem *> *items)
{
    if (!root)
        return;
    for (QQuickItem *child : root->childItems()) {
        items->append(child);
        collect(child, items);
    }
}

bool isInside(const QQuickItem *item, const QQuickItem *ancestor)
{
    for (; item; item = item->parentItem()) {
        if (item == ancestor)
            return true;
    }
    return false;
}

// L'élément est-il réellement à l'écran : visible, dans la fenêtre, dans chaque zone qui le découpe,
// et devant tout le reste en son centre (ni recouvert par un dialogue, ni par un autre panneau) ?
bool onScreen(const QQuickItem *item, QQuickWindow *window)
{
    if (!item || !item->isVisible() || item->width() <= 0 || item->height() <= 0)
        return false;
    const QPointF centre = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    if (centre.x() < 0 || centre.y() < 0 || centre.x() > window->width() || centre.y() > window->height())
        return false;
    for (const QQuickItem *parent = item->parentItem(); parent; parent = parent->parentItem()) {
        if (parent->opacity() <= 0.0)
            return false;
        if (parent->clip() && !parent->contains(parent->mapFromScene(centre)))
            return false;
    }
    const QQuickItem *front = CommandHelp::itemAt(window->contentItem(), centre);
    return front && (isInside(front, item) || isInside(item, front));
}

// Les rangées d'une colonne qui débordent de leur colonne : un réglage qui refuse de rétrécir élargit toute la
// zone, et ses bords (unités, boutons) sortent du cadre. Renvoie une description par débordement.
QStringList widerThanTheirColumn(QQuickItem *root)
{
    QList<QQuickItem *> items;
    collect(root, &items);
    QStringList wide;
    for (QQuickItem *item : std::as_const(items)) {
        QQuickItem *parent = item->parentItem();
        if (!item->isVisible() || !parent)
            continue;
        // Une colonne plus étroite que sa rangée, ou un élément qui dépasse le bout de sa rangée.
        const bool widerThanColumn = parent->inherits("QQuickColumnLayout") && item->width() > parent->width() + 1;
        const bool pastRowEnd = parent->inherits("QQuickRowLayout") && item->x() + item->width() > parent->width() + 1;
        if (!widerThanColumn && !pastRowEnd)
            continue;
        QStringList texts;
        for (QQuickItem *child : item->childItems()) {
            const QString text = child->property("text").toString();
            if (child->isVisible() && !text.isEmpty())
                texts << text.left(40);
        }
        wide << QStringLiteral("%1 px dans %2 px (%3)").arg(item->width()).arg(parent->width()).arg(texts.join(QStringLiteral(" / ")).left(160));
    }
    return wide;
}

} // namespace

bool SelfTest::eventFilter(QObject *watched, QEvent *event)
{
    if (watched != m_ctx.mainWindow || !event->spontaneous())
        return false;
    switch (event->type()) {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Wheel:
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::NativeGesture:
        return true;   // venu de l'opérateur, pas du parcours : écarté le temps de l'essai
    default:
        return false;
    }
}

QQuickItem *SelfTest::uiItem(const QString &objectName) const
{
    QList<QQuickItem *> items;
    collect(m_ctx.mainWindow->contentItem(), &items);
    QQuickItem *hidden = nullptr;
    for (QQuickItem *item : std::as_const(items)) {
        if (item->objectName() != objectName)
            continue;
        if (item->isVisible())
            return item;
        hidden = item;
    }
    return hidden ? hidden : m_ctx.mainWindow->findChild<QQuickItem *>(objectName);
}

QQuickItem *SelfTest::uiButton(const QString &text, const QString &withinObjectName) const
{
    QQuickItem *root = withinObjectName.isEmpty() ? m_ctx.mainWindow->contentItem() : uiItem(withinObjectName);
    QList<QQuickItem *> items;
    collect(root, &items);
    for (QQuickItem *item : std::as_const(items)) {
        if (isButton(item) && item->property("text").toString() == text && onScreen(item, m_ctx.mainWindow))
            return item;
    }
    return nullptr;
}

QQuickItem *SelfTest::uiDelegate(const QString &listObjectName, int index) const
{
    QList<QQuickItem *> items;
    collect(uiItem(listObjectName), &items);
    for (QQuickItem *item : std::as_const(items)) {
        const QVariant value = item->property("index");
        // Une ligne de liste : elle porte son rang et un champ propre au modèle (titre ou libellé).
        if (value.isValid() && value.toInt() == index && (item->property("title").isValid() || item->property("label").isValid()))
            return item;
    }
    return nullptr;
}

QQuickItem *SelfTest::uiListItem(const QString &listObjectName, int position) const
{
    const QQuickItem *list = uiItem(listObjectName);
    QQuickItem *content = list ? list->property("contentItem").value<QQuickItem *>() : nullptr;
    if (!content)
        return nullptr;
    QList<QQuickItem *> rows;
    for (QQuickItem *child : content->childItems()) {
        if (child->isVisible() && child->height() > 0 && child->property("modelData").isValid())
            rows.append(child);
    }
    std::sort(rows.begin(), rows.end(), [](const QQuickItem *a, const QQuickItem *b) { return a->y() < b->y(); });
    return rows.value(position);
}

bool SelfTest::uiShowsText(const QString &text, const QString &withinObjectName) const
{
    QQuickItem *root = withinObjectName.isEmpty() ? m_ctx.mainWindow->contentItem() : uiItem(withinObjectName);
    QList<QQuickItem *> items;
    collect(root, &items);
    for (const QQuickItem *item : std::as_const(items)) {
        if (item->inherits("QQuickText") && item->property("text").toString().contains(text) && onScreen(item, m_ctx.mainWindow))
            return true;
    }
    return false;
}

bool SelfTest::uiClick(QQuickItem *item, int times)
{
    // Hors de vue dans une zone qui défile (lecture biblique, onglet, inspecteur) : on l'y amène, comme à la molette.
    for (QQuickItem *parent = item && !onScreen(item, m_ctx.mainWindow) ? item->parentItem() : nullptr; parent;
         parent = parent->parentItem()) {
        if (!parent->inherits("QQuickFlickable"))
            continue;
        QQuickItem *content = parent->property("contentItem").value<QQuickItem *>();
        // Une liste avec un en-tête (cartes caméra de la Piste 1) commence avant 0 : originX/originY en tiennent compte.
        const QPointF centre = item->mapToItem(content ? content : parent, QPointF(item->width() / 2, item->height() / 2));
        const double originY = parent->property("originY").toDouble();
        const double originX = parent->property("originX").toDouble();
        const double maxY = originY + qMax(0.0, parent->property("contentHeight").toDouble() - parent->height());
        if (maxY > originY)
            parent->setProperty("contentY", qBound(originY, centre.y() - parent->height() / 2, maxY));
        const double maxX = originX + qMax(0.0, parent->property("contentWidth").toDouble() - parent->width());
        if (maxX > originX)
            parent->setProperty("contentX", qBound(originX, centre.x() - parent->width() / 2, maxX));
        settle(150);
        if (onScreen(item, m_ctx.mainWindow))
            break;
    }
    if (!onScreen(item, m_ctx.mainWindow))
        return false;
    const QPointF scene = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    const QPointF global = m_ctx.mainWindow->mapToGlobal(scene);
    for (int i = 0; i < times; ++i) {
        QMouseEvent press(QEvent::MouseButtonPress, scene, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        press.setTimestamp(now());
        QCoreApplication::sendEvent(m_ctx.mainWindow, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, scene, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        release.setTimestamp(now() + 20);
        QCoreApplication::sendEvent(m_ctx.mainWindow, &release);
        if (i + 1 < times)
            settle(40);
    }
    // Deux clics voulus séparés ne doivent pas se lire comme un double-clic.
    settle(times > 1 ? 200 : QGuiApplication::styleHints()->mouseDoubleClickInterval() + 80);
    return true;
}

void SelfTest::uiHover(QQuickItem *item)
{
    const QPointF scene = item ? item->mapToScene(QPointF(item->width() / 2, item->height() / 2)) : QPointF(2, 2);
    QMouseEvent move(QEvent::MouseMove, scene, m_ctx.mainWindow->mapToGlobal(scene), Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    move.setTimestamp(now());
    QCoreApplication::sendEvent(m_ctx.mainWindow, &move);
    settle(160);
}

bool SelfTest::uiDrag(QQuickItem *item, double dx, double dy)
{
    if (!onScreen(item, m_ctx.mainWindow))
        return false;
    const QPointF from = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
    const auto send = [&](QEvent::Type type, const QPointF &scene, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent event(type, scene, m_ctx.mainWindow->mapToGlobal(scene), button, buttons, Qt::NoModifier);
        event.setTimestamp(now());
        QCoreApplication::sendEvent(m_ctx.mainWindow, &event);
        settle(30);
    };
    send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
    // Comme une main : en plusieurs pas, pas d'un bond.
    for (int step = 1; step <= 5; ++step)
        send(QEvent::MouseMove, from + QPointF(dx * step / 5.0, dy * step / 5.0), Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, from + QPointF(dx, dy), Qt::LeftButton, Qt::NoButton);
    settle(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 80);
    return true;
}

void SelfTest::uiType(const QString &text)
{
    for (const QChar character : text) {
        QKeyEvent press(QEvent::KeyPress, 0, Qt::NoModifier, QString(character));
        QCoreApplication::sendEvent(m_ctx.mainWindow, &press);
        QKeyEvent release(QEvent::KeyRelease, 0, Qt::NoModifier, QString(character));
        QCoreApplication::sendEvent(m_ctx.mainWindow, &release);
    }
    settle(80);
}

void SelfTest::uiResize(int width, int height)
{
    m_ctx.mainWindow->resize(width, height);
    waitFor([&] { return m_ctx.mainWindow->width() == width && m_ctx.mainWindow->height() == height; }, 1500);
    settle(350);
}

QJsonObject SelfTest::uiAudit() const
{
    QJsonArray cutCommands;      // libellé d'un bouton ou nom d'une zone coupé : à corriger
    QJsonArray cutContent;       // contenu saisi par l'opérateur, trop long pour sa place : relevé pour information
    QJsonArray cutSilently;      // … et qui n'offre pas sa version entière au survol : à corriger
    QJsonArray muteCommands;     // commande grisée sans raison écrite
    QJsonArray spilled;          // commande qui déborde de sa zone (passe sous un bord) sans pouvoir être atteinte en défilant
    QJsonArray cutInTracks;      // texte coupé dans une carte des Pistes 1 et 2 de la régie : interdit (U1)
    int commands = 0;
    int disabled = 0;
    QList<QQuickItem *> items;
    collect(m_ctx.mainWindow->contentItem(), &items);
    for (const QQuickItem *item : std::as_const(items)) {
        // Les cartes des pistes : toutes, même hors de la vue (la régie défile), pourvu qu'elles soient affichées.
        if (item->isVisible() && item->inherits("QQuickText") && item->property("truncated").toBool()) {
            for (const QQuickItem *parent = item->parentItem(); parent; parent = parent->parentItem()) {
                const QString name = parent->objectName();
                if (name == QLatin1String("regieTrack1") || name == QLatin1String("regieTrack2") || name == QLatin1String("regieSources")) {
                    cutInTracks.append(item->property("text").toString().left(80) + QStringLiteral(" [") + name + QLatin1Char(']'));
                    break;
                }
            }
        }
        if (!onScreen(item, m_ctx.mainWindow))
            continue;
        if (isButton(item) || item->inherits("QQuickComboBox") || item->inherits("QQuickTextField")) {
            // Une commande doit tenir dans sa zone, ou appartenir à une liste qui défile.
            const QQuickItem *zone = nullptr;
            for (const QQuickItem *parent = item->parentItem(); parent; parent = parent->parentItem()) {
                if (parent->inherits("QQuickFlickable"))
                    break;
                if (parent->objectName().endsWith(QLatin1String("Panel"))) {
                    zone = parent;
                    break;
                }
            }
            if (zone) {
                const QRectF inside = zone->mapRectToScene(QRectF(0, 0, zone->width(), zone->height())).adjusted(-1, -1, 1, 1);
                const QRectF own = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
                if (!inside.contains(own)) {
                    const QString label = item->property("text").toString().isEmpty() ? item->objectName() : item->property("text").toString();
                    spilled.append(label.left(50) + QStringLiteral(" [") + zone->objectName() + QLatin1Char(']'));
                }
            }
        }
        if (isButton(item) || item->inherits("QQuickComboBox")) {
            ++commands;
            if (!item->isEnabled()) {
                ++disabled;
                if (item->property("disabledReason").toString().trimmed().isEmpty())
                    muteCommands.append(item->property("text").toString() + QStringLiteral(" [") + item->objectName() + QLatin1Char(']'));
            }
        }
        if (item->inherits("QQuickText") && item->property("truncated").toBool()) {
            const QString text = item->property("text").toString().left(80);
            const QQuickItem *owner = item->parentItem();
            const bool command = owner && (isButton(owner) || (owner->parentItem() && isButton(owner->parentItem())));
            const bool zoneName = item->property("font").value<QFont>().capitalization() == QFont::AllUppercase;
            if (command || zoneName) {
                cutCommands.append(text);
            } else {
                cutContent.append(text);
                // Le rendu d'une diapositive n'est pas un libellé de la régie : il se lit dans l'éditeur, pas au survol.
                bool rendering = false;
                for (const QQuickItem *parent = item->parentItem(); parent && !rendering; parent = parent->parentItem()) {
                    const QByteArray type = parent->metaObject()->className();
                    rendering = type.startsWith("SlideLayer") || type.startsWith("StageView");
                }
                const bool offers = item->property("offersFullText").toBool() || (owner && owner->property("offersFullText").toBool());
                if (!rendering && !offers)
                    cutSilently.append(text + QStringLiteral(" [") + QString::fromLatin1(item->metaObject()->className()) + QLatin1Char(']'));
            }
        }
    }
    return {
        { QStringLiteral("window"), QStringLiteral("%1x%2").arg(m_ctx.mainWindow->width()).arg(m_ctx.mainWindow->height()) },
        { QStringLiteral("commandsOnScreen"), commands },
        { QStringLiteral("disabledCommands"), disabled },
        { QStringLiteral("disabledWithoutReason"), muteCommands },
        { QStringLiteral("cutCommandLabels"), cutCommands },
        { QStringLiteral("cutContentTexts"), cutContent },
        { QStringLiteral("cutWithoutFullText"), cutSilently },
        { QStringLiteral("commandsOutsideTheirZone"), spilled },
        { QStringLiteral("cutInTracks"), cutInTracks },
    };
}

void SelfTest::stepInterface()
{
    QQuickWindow *window = m_ctx.mainWindow;
    LiveSession *live = m_ctx.live;
    QJsonObject scratch;
    window->installEventFilter(this);

    // Chaque vérification est notée à part : le rapport dit laquelle a manqué, pas seulement « échec ».
    QJsonObject details;
    QJsonArray missed;
    bool ok = true;
    const auto begin = [&] {
        details = {};
        missed = {};
        ok = true;
    };
    const auto check = [&](const QString &what, bool passed) {
        if (!passed)
            missed.append(what);
        ok = ok && passed;
        return passed;
    };
    const auto end = [&](const QString &name) {
        if (!missed.isEmpty())
            details.insert(QStringLiteral("missed"), missed);
        record(name, ok, details);
    };
    const auto clean = [&](const QString &where, const QJsonObject &audit) {
        details.insert(where, audit);
        check(where + QStringLiteral(" : aucune commande grisée sans raison"), audit.value(QStringLiteral("disabledWithoutReason")).toArray().isEmpty());
        check(where + QStringLiteral(" : aucun libellé de commande coupé"), audit.value(QStringLiteral("cutCommandLabels")).toArray().isEmpty());
        check(where + QStringLiteral(" : tout texte coupé offre sa version entière au survol"),
              audit.value(QStringLiteral("cutWithoutFullText")).toArray().isEmpty());
        check(where + QStringLiteral(" : aucune commande ne déborde de sa zone"),
              audit.value(QStringLiteral("commandsOutsideTheirZone")).toArray().isEmpty());
    };
    // Ce que dit l'interface, lu dans la fenêtre elle-même.
    const auto shownText = [&](const QString &objectName, const char *property = "text") {
        const QQuickItem *item = uiItem(objectName);
        return item && onScreen(item, window) ? item->property(property).toString() : QString();
    };
    const auto tooltipText = [&] {
        QList<QQuickItem *> items;
        collect(window->contentItem(), &items);
        for (const QQuickItem *item : std::as_const(items)) {
            if (!item->inherits("QQuickText") || !item->isVisible())
                continue;
            for (const QQuickItem *parent = item->parentItem(); parent; parent = parent->parentItem()) {
                // Infobulle de Qt Quick Controls : un élément de fenêtre surgissante dont le contenu est ce texte.
                if (parent->inherits("QQuickPopupItem") && parent->isVisible() && parent->opacity() > 0.5)
                    return item->property("text").toString();
            }
        }
        return QString();
    };
    const Service &service = m_ctx.document->service();

    // --- 1. Fenêtre vide : zones nommées, et des commandes grisées qui s'expliquent ---------------
    begin();
    uiResize(1470, 880);
    {
        QJsonArray titles;
        for (const QString &zone : { QStringLiteral("libraryPanel"), QStringLiteral("rundownPanel"), QStringLiteral("editionPanel"),
                                     QStringLiteral("inspectorPanel") }) {
            const QQuickItem *panel = uiItem(zone);
            const QString title = panel ? panel->property("title").toString() : QString();
            titles.append(title);
            check(QStringLiteral("zone ") + zone + QStringLiteral(" nommée et visible"), panel && panel->isVisible() && !title.isEmpty());
        }
        details.insert(QStringLiteral("zones"), titles);
        const QQuickItem *liveMonitor = uiItem(QStringLiteral("liveMonitor"));
        const QQuickItem *nextMonitor = uiItem(QStringLiteral("nextMonitor"));
        // Rien n'a été envoyé et aucune sortie n'est ouverte : le moniteur ne prétend pas être « en direct ».
        check(QStringLiteral("moniteur du programme : EN ATTENTE tant que rien n'est envoyé"),
              liveMonitor && liveMonitor->property("zone").toString() == QStringLiteral("EN ATTENTE") && !uiShowsText(QStringLiteral("EN DIRECT")));
        check(QStringLiteral("moniteur SUIVANT"), nextMonitor && nextMonitor->property("zone").toString() == QLatin1String("SUIVANT"));
        check(QStringLiteral("barre supérieure sur une seule ligne"),
              uiItem(QStringLiteral("roomChip")) && uiItem(QStringLiteral("newServiceButton"))
                  && qAbs(uiItem(QStringLiteral("roomChip"))->mapToScene(QPointF(0, 0)).y()
                          - uiItem(QStringLiteral("newServiceButton"))->mapToScene(QPointF(0, 0)).y()) < 4);

        // Survol d'une commande grisée : la raison s'affiche dans la barre d'état.
        QQuickItem *play = uiItem(QStringLiteral("playButton"));
        uiHover(play);
        const QQuickItem *hint = uiItem(QStringLiteral("commandHint"));
        details.insert(QStringLiteral("hintOnHover"), hint ? hint->property("text").toString() : QString());
        check(QStringLiteral("raison affichée au survol"),
              play && !play->isEnabled() && hint && hint->isVisible()
                  && hint->property("text").toString().contains(play->property("disabledReason").toString()));
        capture(window, QStringLiteral("i00-vide-raison-au-survol.png"), &scratch);

        // Clic sur cette commande : une réponse, et rien d'autre ne bouge.
        const QPointF centre = play ? play->mapToScene(QPointF(play->width() / 2, play->height() / 2)) : QPointF();
        QMouseEvent press(QEvent::MouseButtonPress, centre, window->mapToGlobal(centre), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, centre, window->mapToGlobal(centre), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(window, &release);
        settle(300);
        const QQuickItem *notice = uiItem(QStringLiteral("noticeBanner"));
        details.insert(QStringLiteral("answerOnClick"), notice ? notice->property("message").toString() : QString());
        check(QStringLiteral("réponse au clic sur une commande grisée"),
              notice && notice->isVisible() && notice->property("message").toString().contains(QStringLiteral("indisponible")));
        check(QStringLiteral("le clic n'a rien déclenché"), !live->isServiceOpen() && !m_ctx.media->isLoaded());
        uiHover(nullptr);
        clean(QStringLiteral("fenêtre vide"), uiAudit());
    }
    end(QStringLiteral("Interface : zones nommées, commande grisée expliquée au survol et au clic"));

    // --- 2. Créer puis renommer un service, à la souris et au clavier ---------------------------
    begin();
    {
        // Diagnostic : ce que l'essai voit à l'endroit du bouton.
        const QQuickItem *button = uiItem(QStringLiteral("newServiceButton"));
        if (button) {
            const QPointF centre = button->mapToScene(QPointF(button->width() / 2, button->height() / 2));
            const QQuickItem *front = CommandHelp::itemAt(window->contentItem(), centre);
            QStringList chain;
            for (const QQuickItem *item = front; item && chain.size() < 6; item = item->parentItem())
                chain << QString::fromLatin1(item->metaObject()->className()) + QLatin1Char('#') + item->objectName();
            details.insert(QStringLiteral("diagnostic"), QStringLiteral("bouton %1x%2 visible=%3 centre=%4,%5 devant=%6")
                .arg(button->width()).arg(button->height()).arg(button->isVisible()).arg(centre.x()).arg(centre.y()).arg(chain.join(QStringLiteral(" < "))));
        }
    }
    // On tape seulement quand le champ du dialogue a le clavier (le dialogue s'ouvre en fondu).
    const auto promptHasFocus = [&] {
        for (const QQuickItem *item = window->activeFocusItem(); item; item = item->parentItem()) {
            if (item->objectName() == QLatin1String("promptField"))
                return true;
        }
        return false;
    };
    check(QStringLiteral("clic sur « Nouveau service »"), uiClick(uiItem(QStringLiteral("newServiceButton"))));
    check(QStringLiteral("le dialogue demande un nom"), uiItem(QStringLiteral("promptField")) && uiItem(QStringLiteral("promptField"))->isVisible()
                                                       && waitFor(promptHasFocus, 3000));
    uiType(QStringLiteral("Culte d'essai — interface"));
    check(QStringLiteral("clic sur « Créer »"), uiClick(uiButton(QStringLiteral("Créer"))));
    check(QStringLiteral("service ouvert sous le nom saisi"), live->isServiceOpen() && live->serviceName() == QStringLiteral("Culte d'essai — interface"));
    check(QStringLiteral("clic sur « Renommer »"), uiClick(uiItem(QStringLiteral("renameServiceButton"))) && waitFor(promptHasFocus, 3000));
    uiType(QStringLiteral("Culte renommé"));
    QQuickItem *confirmRename = nullptr;
    {
        // Deux boutons portent ce mot : celui de la barre, recouvert par le dialogue, ne se clique pas.
        QList<QQuickItem *> items;
        collect(window->contentItem(), &items);
        for (QQuickItem *item : std::as_const(items)) {
            if (isButton(item) && item->property("text").toString() == QLatin1String("Renommer") && onScreen(item, window)
                && item->objectName() != QLatin1String("renameServiceButton"))
                confirmRename = item;
        }
    }
    check(QStringLiteral("clic sur « Renommer » du dialogue"), uiClick(confirmRename));
    details.insert(QStringLiteral("serviceName"), live->serviceName());
    check(QStringLiteral("service renommé"), live->serviceName() == QStringLiteral("Culte renommé"));
    end(QStringLiteral("Interface : service créé puis renommé depuis la barre supérieure"));

    // --- 3. Organiser le déroulé ----------------------------------------------------------------------
    begin();
    check(QStringLiteral("+ Section"), uiClick(uiItem(QStringLiteral("addSectionButton"))) && service.items.size() == 1);
    check(QStringLiteral("+ Élément libre"), uiClick(uiItem(QStringLiteral("addFreeItemButton"))) && service.items.size() == 2);
    check(QStringLiteral("+ Élément libre (second)"), uiClick(uiItem(QStringLiteral("addFreeItemButton"))) && service.items.size() == 3);
    check(QStringLiteral("la première ligne est la section"), service.items.value(0).kind == QLatin1String("section"));
    check(QStringLiteral("clic sur la troisième ligne : sélection"), uiClick(uiDelegate(QStringLiteral("rundownList"), 2)) && live->selectedItem() == 2);
    {
        const QString moved = service.items.value(2).id;
        check(QStringLiteral("▲ : l'élément monte"), uiClick(uiButton(QStringLiteral("▲"), QStringLiteral("rundownPanel")))
                                                          && service.items.value(1).id == moved && live->selectedItem() == 1);
    }
    check(QStringLiteral("Dupliquer"), uiClick(uiItem(QStringLiteral("duplicateItemButton"))) && service.items.size() == 4);
    check(QStringLiteral("Supprimer"), uiClick(uiItem(QStringLiteral("removeItemButton"))) && service.items.size() == 3);
    // Une section n'a pas de diapositive : « Envoyer en direct » le dit au lieu de ne rien faire.
    check(QStringLiteral("clic sur la section"), uiClick(uiDelegate(QStringLiteral("rundownList"), 0)) && live->selectedItem() == 0);
    {
        const QQuickItem *send = uiItem(QStringLiteral("sendLiveButton"));
        details.insert(QStringLiteral("sectionReason"), send ? send->property("disabledReason").toString() : QString());
        check(QStringLiteral("« Envoyer en direct » explique qu'une section n'a pas de diapositive"),
              send && !send->isEnabled() && send->property("disabledReason").toString().contains(QStringLiteral("section")));
    }
    details.insert(QStringLiteral("items"), int(service.items.size()));
    end(QStringLiteral("Interface : sections et éléments ajoutés, déplacés, dupliqués, supprimés"));

    // --- 4. Bibliothèque : chants et médias ajoutés au déroulé --------------------------------------------
    begin();
    QString videoId;
    {
        // Les fichiers s'importent par un dialogue du système, qu'un essai ne peut pas piloter : l'import
        // passe ici par les fonctions que ce dialogue appelle ; tout le reste se fait à la souris.
        const QVariantMap text = m_ctx.studio->readTextFile(QUrl::fromLocalFile(sample(QStringLiteral("chants/chant-exemple.txt"))));
        check(QStringLiteral("chant d'exemple enregistré"),
              m_ctx.studio->saveSong({}, text.value(QStringLiteral("text")).toString(), QStringLiteral("owned")).value(QStringLiteral("ok")).toBool());
        QString imageId;
        QString message;
        check(QStringLiteral("image importée"), importMedia(sample(QStringLiteral("media/lyne-mire.png")), false, &imageId, &message));
        check(QStringLiteral("vidéo importée"), importMedia(sample(QStringLiteral("media/lyne-mire-h264-aac.mp4")), true, &videoId, &message));
        details.insert(QStringLiteral("videoImport"), message);

        uiClick(uiDelegate(QStringLiteral("rundownList"), 2));
        const int before = int(service.items.size());
        check(QStringLiteral("onglet Chants"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
        check(QStringLiteral("« + » ajoute le chant au déroulé"),
              uiClick(uiButton(QStringLiteral("+"), QStringLiteral("libraryPanel"))) && service.items.size() == before + 1
                  && service.items.value(live->selectedItem()).kind == QLatin1String("song"));
        check(QStringLiteral("onglet Médias"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        m_ctx.studio->setProperty("mediaSearch", QStringLiteral("h264"));
        settle(250);
        check(QStringLiteral("« + » ajoute la vidéo au déroulé"),
              uiClick(uiButton(QStringLiteral("+"), QStringLiteral("libraryPanel"))) && service.items.size() == before + 2
                  && service.items.value(live->selectedItem()).kind == QLatin1String("media"));
        m_ctx.studio->setProperty("mediaSearch", QString());
        check(QStringLiteral("onglet Périphériques, nom entier"), uiClick(uiButton(QStringLiteral("Périphériques"), QStringLiteral("libraryPanel"))));
        check(QStringLiteral("retour à l'onglet Chants"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
        details.insert(QStringLiteral("items"), int(service.items.size()));
    }
    end(QStringLiteral("Interface : chant et vidéo ajoutés au déroulé depuis la bibliothèque"));

    const auto indexOfKind = [&](const QString &kind) {
        int found = -1;
        for (int i = 0; i < service.items.size(); ++i) {
            if (service.items.at(i).kind == kind)
                found = i;
        }
        return found;
    };

    // --- 5. Prévisualiser, envoyer en direct, enchaîner --------------------------------------------------
    begin();
    {
        const int song = indexOfKind(QStringLiteral("song"));
        check(QStringLiteral("clic sur le chant dans le déroulé"), song >= 0 && uiClick(uiDelegate(QStringLiteral("rundownList"), song)) && live->selectedItem() == song);
        const QQuickItem *edition = uiItem(QStringLiteral("editionPanel"));
        check(QStringLiteral("la zone Édition annonce l'élément choisi"), edition && edition->property("subtitle").toString() == service.items.value(song).title);
        check(QStringLiteral("clic sur la 2e vignette : sélection, rien à l'antenne"),
              uiClick(uiDelegate(QStringLiteral("slideGrid"), 1)) && live->selectedSlide() == 1 && !live->isOnAir());
        check(QStringLiteral("moniteur du programme vide avant l'envoi"), uiShowsText(QStringLiteral("Rien au programme"), QStringLiteral("liveMonitor")));
        check(QStringLiteral("« Envoyer en direct »"), uiClick(uiItem(QStringLiteral("sendLiveButton"))) && live->isOnAir()
                                                           && live->liveItem() == song && live->liveSlide() == 1);
        check(QStringLiteral("« Suivant »"), uiClick(uiItem(QStringLiteral("nextButton"))) && live->liveSlide() == 2);
        check(QStringLiteral("« Précédent »"), uiClick(uiItem(QStringLiteral("previousButton"))) && live->liveSlide() == 1);
        {
            QQuickItem *first = uiDelegate(QStringLiteral("slideGrid"), 0);
            const bool visible = onScreen(first, window);
            const bool clicked = uiClick(first, 2);
            details.insert(QStringLiteral("doubleClick"), QStringLiteral("vignette visible=%1 clic=%2 sélection=%3 antenne=%4")
                .arg(visible).arg(clicked).arg(live->selectedSlide()).arg(live->liveSlide()));
            check(QStringLiteral("double-clic sur une vignette : à l'antenne"), clicked && live->liveSlide() == 0);
        }
        // En enchaînant, la vignette à l'antenne reste visible dans la zone Édition, sans défilement à la main.
        {
            bool kept = true;
            QJsonArray trail;
            const int last = int(service.items.value(song).slides.size()) - 1;
            while (live->liveItem() == song && live->liveSlide() < last) {
                const int before = live->liveSlide();
                uiClick(uiItem(QStringLiteral("nextButton")));
                settle(250);
                if (live->liveSlide() == before)
                    break;
                const bool visible = onScreen(uiDelegate(QStringLiteral("slideGrid"), live->liveSlide()), window);
                trail.append(QStringLiteral("diapositive %1 : %2").arg(live->liveSlide() + 1).arg(visible ? QStringLiteral("en vue") : QStringLiteral("hors de vue")));
                kept = kept && visible;
            }
            details.insert(QStringLiteral("liveThumbnailTrail"), trail);
            check(QStringLiteral("la vignette à l'antenne reste en vue quand on enchaîne"), kept && live->liveItem() == song && live->liveSlide() == last);
        }
        // Vignettes plus petites : tout le chant tient à l'écran ; puis retour à la taille d'origine.
        check(QStringLiteral("vignettes plus petites"), uiClick(uiItem(QStringLiteral("smallerThumbnailsButton")))
                                                            && onScreen(uiDelegate(QStringLiteral("slideGrid"), 0), window)
                                                            && onScreen(uiDelegate(QStringLiteral("slideGrid"), 4), window));
        check(QStringLiteral("vignettes à leur taille d'origine"), uiClick(uiItem(QStringLiteral("largerThumbnailsButton"))));

        // Aucune sortie n'est ouverte : la pastille « Salle » le dit, au lieu de laisser croire que la salle voit le direct.
        const QQuickItem *room = uiItem(QStringLiteral("roomChip"));
        const QQuickItem *stream = uiItem(QStringLiteral("streamChip"));
        details.insert(QStringLiteral("roomChip"), room ? room->property("label").toString() : QString());
        details.insert(QStringLiteral("streamChip"), stream ? stream->property("label").toString() : QString());
        check(QStringLiteral("pastille Salle : sortie fermée, non pleine"),
              room && room->property("label").toString() == QStringLiteral("sortie fermée") && !room->property("filled").toBool());
        check(QStringLiteral("pastille Streaming : non relié, distincte de la salle"),
              stream && stream->property("label").toString() == QStringLiteral("non relié"));
        capture(window, QStringLiteral("i01-en-direct.png"), &scratch);
    }
    end(QStringLiteral("Interface : prévisualisation, envoi en direct, suivant, précédent, double-clic"));

    // --- État d'antenne : sortie fermée, ouverte et confirmée, suivant, refermée ; streaming non relié ------------
    begin();
    {
        AirStatus *air = m_ctx.air;
        OutputController *output = m_ctx.audienceOutput;
        const int item = live->liveItem();
        const int slide = live->liveSlide();
        const QString closedRoom = QStringLiteral("Salle : sortie fermée — rien n'est projeté");

        // 1. Sortie fermée : la diapositive est au programme, rien ne dit « en direct ».
        check(QStringLiteral("sortie fermée au départ"), output->stateKey() == QLatin1String("closed") && live->isOnAir() && !air->isLive());
        check(QStringLiteral("fermée : moniteur « AU PROGRAMME »"), shownText(QStringLiteral("liveMonitor"), "zone") == QStringLiteral("AU PROGRAMME"));
        check(QStringLiteral("fermée : la raison est écrite sur le moniteur"), uiShowsText(QStringLiteral("SORTIE FERMÉE"), QStringLiteral("liveMonitor"))
                                                                               && uiShowsText(QStringLiteral("la salle ne voit rien"), QStringLiteral("liveMonitor")));
        check(QStringLiteral("fermée : étiquette du déroulé « AU PROGRAMME »"),
              shownText(QStringLiteral("rundownProgramBadge"), "fullText") == QStringLiteral("AU PROGRAMME"));
        check(QStringLiteral("fermée : étiquette de la vignette « AU PROGRAMME »"),
              shownText(QStringLiteral("slideProgramBadge"), "fullText") == QStringLiteral("AU PROGRAMME"));
        check(QStringLiteral("fermée : « EN DIRECT » n'apparaît nulle part"), !uiShowsText(QStringLiteral("EN DIRECT")));
        // U2 : la barre d'état dit ce qui est à l'antenne et où cela va, en une phrase, la même que le moniteur.
        details.insert(QStringLiteral("antennaClosed"), shownText(QStringLiteral("roomSegment")));
        check(QStringLiteral("fermée : la barre d'état le dit, avec ce qui est à l'antenne"),
              shownText(QStringLiteral("roomSegment")) == QStringLiteral("ANTENNE : %1 → %2").arg(air->programSummary(), closedRoom));
        check(QStringLiteral("fermée : le moniteur titre la même scène et dit « AUCUN SIGNAL »"),
              shownText(QStringLiteral("liveMonitor"), "heading") == air->programSummary() && air->programSignal() == QStringLiteral("AUCUN SIGNAL")
                  && shownText(QStringLiteral("liveMonitorSignal")) == QStringLiteral("AUCUN SIGNAL"));
        details.insert(QStringLiteral("journalClosed"), Journal::instance()->lastMessage());
        check(QStringLiteral("fermée : le journal ne dit pas « En direct »"),
              Journal::instance()->lastMessage().startsWith(QStringLiteral("Au programme (sortie fermée)"))
                  && !uiItem(QStringLiteral("journalSegment"))->isVisible());
        check(QStringLiteral("fermée : pastille Salle « sortie fermée », non pleine"),
              shownText(QStringLiteral("roomChip"), "label") == QStringLiteral("sortie fermée") && !uiItem(QStringLiteral("roomChip"))->property("filled").toBool());
        check(QStringLiteral("streaming non relié : pastille et barre d'état, à part de la salle"),
              shownText(QStringLiteral("streamChip"), "label") == QStringLiteral("non relié")
                  && shownText(QStringLiteral("streamSegment")) == QStringLiteral("Streaming : non relié"));
        capture(window, QStringLiteral("i20-sortie-fermee.png"), &scratch);

        // 2. Sortie ouverte (fenêtre de test) : « en direct » seulement quand le moteur a confirmé l'affichage.
        const bool opened = output->open(m_ctx.screens->primaryId(), QStringLiteral("windowed"));
        details.insert(QStringLiteral("stateRightAfterOpen"), output->stateKey());
        check(QStringLiteral("sortie demandée"), opened);
        check(QStringLiteral("pas « en direct » avant la confirmation du moteur"), air->isLive() == output->isShowing());
        const bool confirmed = waitFor([&] { return output->isShowing(); }, 5000);
        window->requestActivate();
        settle(350);
        details.insert(QStringLiteral("roomSegmentOpen"), shownText(QStringLiteral("roomSegment")));
        check(QStringLiteral("affichage confirmé par le moteur"), confirmed && air->isLive());
        check(QStringLiteral("ouverte : moniteur « EN DIRECT »"), shownText(QStringLiteral("liveMonitor"), "zone") == QStringLiteral("EN DIRECT")
                                                                      && !uiShowsText(QStringLiteral("SORTIE FERMÉE"), QStringLiteral("liveMonitor")));
        check(QStringLiteral("ouverte : étiquettes du déroulé et de la vignette « EN DIRECT »"),
              shownText(QStringLiteral("rundownProgramBadge"), "fullText") == QStringLiteral("EN DIRECT")
                  && shownText(QStringLiteral("slideProgramBadge"), "fullText") == QStringLiteral("EN DIRECT"));
        check(QStringLiteral("ouverte : pastille Salle « en direct », pleine"),
              shownText(QStringLiteral("roomChip"), "label") == QStringLiteral("en direct") && uiItem(QStringLiteral("roomChip"))->property("filled").toBool());
        check(QStringLiteral("ouverte : la barre d'état nomme l'écran"), shownText(QStringLiteral("roomSegment")).contains(QStringLiteral(" → Salle : projection sur «")));
        check(QStringLiteral("ouverte : l'opérateur est prévenu"), uiShowsText(QStringLiteral("est en direct")));
        check(QStringLiteral("ouverte : le streaming reste « non relié »"), shownText(QStringLiteral("streamChip"), "label") == QStringLiteral("non relié"));

        // Le cadre de sortie montre l'image que la sortie vient réellement d'afficher.
        OutputTap *tap = output->tap();
        const QQuickItem *mirror = uiItem(QStringLiteral("outputMirror"));
        const bool received = waitFor([&] { return mirror && mirror->isVisible() && mirror->property("hasFrame").toBool(); }, 4000);
        settle(200);
        check(QStringLiteral("cadre : l'image réelle de la sortie est reçue"), received && tap->isWatching());
        check(QStringLiteral("cadre : marqué « IMAGE DE LA SORTIE »"), uiShowsText(QStringLiteral("IMAGE DE LA SORTIE"), QStringLiteral("liveMonitor"))
                                                                         && !uiShowsText(QStringLiteral("APERÇU CALCULÉ"), QStringLiteral("liveMonitor")));
        const auto sameAsOutput = [&](const QString &what, QJsonObject *where) {
            // L'image du cadre et celle que Qt dit avoir à l'écran de sortie, au même instant.
            settle(300);
            const QImage shown = tap->frame();
            const QImage onOutput = output->view() ? output->view()->grabWindow() : QImage();
            const double gap = imageDifference(shown, onOutput);
            where->insert(what, gap);
            return !shown.isNull() && !onOutput.isNull() && gap < 2.0;
        };
        check(QStringLiteral("cadre : identique à l'image de la sortie"), sameAsOutput(QStringLiteral("frameVsOutput"), &details));
        const QImage beforeNext = tap->frame();
        capture(window, QStringLiteral("i21-sortie-ouverte.png"), &scratch);
        if (output->view())
            capture(output->view(), QStringLiteral("i21-sortie-ouverte-image.png"), &scratch);

        // 3. Élément suivant pendant le direct : les étiquettes suivent, le moniteur SUIVANT annonce la suite.
        check(QStringLiteral("« Précédent » en direct"), uiClick(uiItem(QStringLiteral("previousButton"))) && live->liveSlide() == slide - 1);
        details.insert(QStringLiteral("journalLive"), Journal::instance()->lastMessage());
        check(QStringLiteral("le journal dit « En direct : … »"), Journal::instance()->lastMessage().startsWith(QStringLiteral("En direct : ")));
        details.insert(QStringLiteral("signalLive"), air->programSignal());
        check(QStringLiteral("ouverte : le moniteur dit le signal réel (actif ou image fixe, avec sa définition)"),
              (air->programSignal().startsWith(QStringLiteral("SIGNAL ACTIF")) || air->programSignal().startsWith(QStringLiteral("IMAGE FIXE")))
                  && shownText(QStringLiteral("liveMonitorSignal")) == air->programSignal());
        check(QStringLiteral("moniteur SUIVANT : la diapositive qui vient"),
              shownText(QStringLiteral("nextMonitor"), "zone") == QStringLiteral("SUIVANT") && live->hasNext()
                  && shownText(QStringLiteral("nextMonitor"), "heading") == live->nextLabel());
        check(QStringLiteral("« Suivant » en direct"), uiClick(uiItem(QStringLiteral("nextButton"))) && live->liveSlide() == slide && air->isLive()
                                                           && shownText(QStringLiteral("slideProgramBadge"), "fullText") == QStringLiteral("EN DIRECT"));
        // Le cadre suit : après un aller-retour, il montre de nouveau la sortie, image pour image.
        check(QStringLiteral("cadre : suit la sortie après « Précédent » puis « Suivant »"),
              sameAsOutput(QStringLiteral("frameVsOutputAfterNext"), &details));
        {
            // « Précédent » seul : le cadre change avec la sortie.
            const int serial = tap->frameSerial();
            uiClick(uiItem(QStringLiteral("previousButton")));
            const bool moved = waitFor([&] { return tap->frameSerial() > serial; }, 3000);
            const double changed = imageDifference(beforeNext, tap->frame());
            details.insert(QStringLiteral("frameChangeOnPrevious"), changed);
            check(QStringLiteral("cadre : l'image change quand la sortie change"), moved && changed > 2.0
                                                                                      && sameAsOutput(QStringLiteral("frameVsOutputAfterPrevious"), &details));
            uiClick(uiItem(QStringLiteral("nextButton")));
            settle(250);
        }
        // Sélecteur : le Retour scène, fermé ici — le cadre et son libellé le disent, sans image inventée.
        {
            check(QStringLiteral("sélecteur du cadre"), uiClick(uiItem(QStringLiteral("frameOutputBox"))));
            settle(250);
            check(QStringLiteral("choix « Retour scène »"), uiClick(uiButton(QStringLiteral("Retour scène"))));
            settle(300);
            details.insert(QStringLiteral("frameCaptionStage"), shownText(QStringLiteral("frameCaption")));
            check(QStringLiteral("cadre sur le Retour scène : libellé et état"),
                  shownText(QStringLiteral("liveMonitor"), "zone") == QStringLiteral("RETOUR SCÈNE")
                      && shownText(QStringLiteral("frameCaption")).startsWith(QStringLiteral("Retour scène fermé"))
                      && !uiItem(QStringLiteral("outputMirror"))->isVisible()
                      && !uiShowsText(QStringLiteral("APERÇU CALCULÉ"), QStringLiteral("liveMonitor")));
            check(QStringLiteral("la prise d'image de l'Assemblée s'arrête quand personne ne la regarde"), !tap->isWatching());
            capture(window, QStringLiteral("i26-cadre-retour-scene.png"), &scratch);
            uiClick(uiItem(QStringLiteral("frameOutputBox")));
            settle(250);
            check(QStringLiteral("retour au cadre « Assemblée »"), uiClick(uiButton(QStringLiteral("Assemblée"))));
            const bool back = waitFor([&] { return uiItem(QStringLiteral("outputMirror"))->property("hasFrame").toBool() && tap->isWatching(); }, 3000);
            check(QStringLiteral("cadre de nouveau sur l'image réelle de l'Assemblée"), back && shownText(QStringLiteral("liveMonitor"), "zone") == QStringLiteral("EN DIRECT"));
        }
        clean(QStringLiteral("sortie ouverte"), uiAudit());

        // Retoucher la diapositive au programme : la sortie n'en sait rien jusqu'à « Appliquer au direct ».
        {
            const int liveSlide = live->liveSlide();
            check(QStringLiteral("hors antenne : vignette de la diapositive au programme"),
                  uiClick(uiDelegate(QStringLiteral("slideGrid"), liveSlide)) && live->selectedItem() == live->liveItem()
                      && live->selectedSlide() == liveSlide);
            const QQuickItem *strip = uiItem(QStringLiteral("programEditStrip"));
            check(QStringLiteral("hors antenne : la bande le rappelle, « Appliquer » grisé tant que rien n'est retouché"),
                  strip && strip->isVisible() && !uiItem(QStringLiteral("applyEditsButton"))->isEnabled()
                      && !uiItem(QStringLiteral("applyEditsButton"))->property("disabledReason").toString().isEmpty());
            const QVariantMap sent = live->programSlide();
            settle(300);
            const QImage shownBefore = tap->frame();
            check(QStringLiteral("hors antenne : « Scène »"), uiClick(uiItem(QStringLiteral("sceneButton"))));
            check(QStringLiteral("hors antenne : un objet de la diapositive au programme est déplacé à la souris"),
                  uiDrag(uiItem(QStringLiteral("sceneObject-0")), 70, -60) && live->isProgramPending());
            settle(500);
            details.insert(QStringLiteral("frameChangeWhilePending"), imageDifference(shownBefore, tap->frame()));
            check(QStringLiteral("hors antenne : le programme et l'image de la sortie n'ont pas bougé"),
                  live->programSlide() == sent && imageDifference(shownBefore, tap->frame()) < 0.5
                      && sameAsOutput(QStringLiteral("frameVsOutputWhilePending"), &details));
            check(QStringLiteral("hors antenne : « RETOUCHES EN ATTENTE » sur le cadre de sortie"),
                  uiShowsText(QStringLiteral("RETOUCHES EN ATTENTE"), QStringLiteral("liveMonitor")) && air->isLive());
            capture(window, QStringLiteral("i27-retouche-hors-antenne.png"), &scratch);
            const int serial = tap->frameSerial();
            check(QStringLiteral("« Appliquer au direct »"), uiClick(uiItem(QStringLiteral("applyEditsButton"))) && !live->isProgramPending()
                                                                 && live->programSlide() != sent);
            // Une image en cours de rendu au moment du clic peut encore montrer l'ancienne version : on attend
            // l'image qui porte la retouche (dans les 3 s).
            // Relevé de l'état de la relecture pendant l'attente, gardé si l'image attendue ne vient pas.
            QStringList tapTrace;
            QElapsedTimer traceClock;
            traceClock.start();
            const bool updated = waitFor([&] {
                if (tapTrace.size() < 40 && traceClock.elapsed() >= tapTrace.size() * 100)
                    tapTrace << QStringLiteral("%1ms serial=%2 regarde=%3 rendu/s=%4 relu/s=%5 sortie=%6 visible=%7 devant=%8")
                                    .arg(traceClock.elapsed()).arg(tap->frameSerial()).arg(tap->isWatching())
                                    .arg(tap->renderRate()).arg(tap->captureRate()).arg(m_ctx.audienceOutput->stateKey())
                                    .arg(m_ctx.audienceOutput->view() && m_ctx.audienceOutput->view()->isExposed())
                                    .arg(QGuiApplication::focusWindow() ? QGuiApplication::focusWindow()->objectName() + QLatin1Char('/')
                                                                              + QGuiApplication::focusWindow()->title() : QString());
                return tap->frameSerial() > serial && imageDifference(shownBefore, tap->frame()) > 1.0;
            }, 3000);
            if (!updated)
                details.insert(QStringLiteral("tapTraceOnApply"), tapTrace.join(QStringLiteral(" | ")));
            details.insert(QStringLiteral("framesUntilApplied"), tap->frameSerial() - serial);
            {   // Diagnostic : quel objet a bougé, et de combien, entre la version envoyée et la version appliquée.
                const QVariantList beforeObjects = sent.value(QStringLiteral("objects")).toList();
                const QVariantList afterObjects = live->programSlide().value(QStringLiteral("objects")).toList();
                QStringList moved;
                for (int i = 0; i < qMin(beforeObjects.size(), afterObjects.size()); ++i) {
                    const QVariantMap a = beforeObjects.at(i).toMap(), b = afterObjects.at(i).toMap();
                    if (a.value(QStringLiteral("x")) != b.value(QStringLiteral("x")) || a.value(QStringLiteral("y")) != b.value(QStringLiteral("y")))
                        moved << QStringLiteral("%1 « %2 » %3,%4 → %5,%6").arg(i).arg(b.value(QStringLiteral("text")).toString().left(20))
                                     .arg(a.value(QStringLiteral("x")).toDouble(), 0, 'f', 3).arg(a.value(QStringLiteral("y")).toDouble(), 0, 'f', 3)
                                     .arg(b.value(QStringLiteral("x")).toDouble(), 0, 'f', 3).arg(b.value(QStringLiteral("y")).toDouble(), 0, 'f', 3);
                }
                details.insert(QStringLiteral("movedOnApply"), moved.join(QStringLiteral(" | ")));
            }
            details.insert(QStringLiteral("frameChangeOnApply"), imageDifference(shownBefore, tap->frame()));
            check(QStringLiteral("appliquée : la sortie montre la retouche"),
                  updated && imageDifference(shownBefore, tap->frame()) > 1.0 && sameAsOutput(QStringLiteral("frameVsOutputAfterApply"), &details));
            // L'essai rend la diapositive comme il l'a trouvée.
            m_ctx.studio->undo();
            live->applyProgramEdits();
            check(QStringLiteral("hors antenne : retour aux vignettes"), uiClick(uiItem(QStringLiteral("sceneButton"))));
        }

        // 4. Sortie refermée : l'étiquette tombe, l'opérateur est averti, le programme et le service restent.
        output->close();
        settle(350);
        check(QStringLiteral("refermée : plus rien n'est « en direct »"), !air->isLive() && !uiShowsText(QStringLiteral("EN DIRECT"))
                                                                              && shownText(QStringLiteral("liveMonitor"), "zone") == QStringLiteral("AU PROGRAMME"));
        check(QStringLiteral("refermée : la barre d'état le dit"), shownText(QStringLiteral("roomSegment")).endsWith(QStringLiteral(" → ") + closedRoom));
        check(QStringLiteral("refermée : l'opérateur est averti"), uiShowsText(QStringLiteral("la salle ne voit plus rien")));
        check(QStringLiteral("refermée : le programme est conservé"), live->isOnAir() && live->liveItem() == item && live->liveSlide() == slide);
        check(QStringLiteral("refermée : le cadre montre un aperçu calculé, marqué comme tel"),
              !uiItem(QStringLiteral("outputMirror"))->isVisible() && uiItem(QStringLiteral("computedProgram"))->isVisible()
                  && uiShowsText(QStringLiteral("APERÇU CALCULÉ · NON PROJETÉ"), QStringLiteral("liveMonitor"))
                  && !uiShowsText(QStringLiteral("IMAGE DE LA SORTIE"), QStringLiteral("liveMonitor")));
        capture(window, QStringLiteral("i22-sortie-refermee.png"), &scratch);
        clean(QStringLiteral("sortie refermée"), uiAudit());
    }
    end(QStringLiteral("Interface : état d'antenne — sortie fermée (AU PROGRAMME), ouverte et confirmée (EN DIRECT), suivant, refermée ; streaming non relié"));

    // --- Libellés longs : titres, noms de médias, passages — lisibles, et entiers au survol ------------------------
    begin();
    {
        const QString longTitle = QStringLiteral("Cantique d'ouverture de la célébration du dimanche matin — version longue avec reprise finale de l'assemblée");
        const int song = indexOfKind(QStringLiteral("song"));
        const QString original = service.items.value(song).title;
        check(QStringLiteral("un titre très long est donné au chant"), song >= 0 && m_ctx.studio->setItemField(song, QStringLiteral("title"), longTitle));
        // Un nom de média très long, dans la bibliothèque.
        QList<MediaAsset> assets = m_ctx.library->media();
        QString assetId;
        QString assetName;
        if (!assets.isEmpty()) {
            MediaAsset asset = assets.first();
            assetId = asset.id;
            assetName = asset.name;
            asset.name = QStringLiteral("Vidéo d'annonce de la rentrée — montage final validé par l'équipe communication, export 1080p");
            m_ctx.library->saveMedia(asset);
        }
        settle(400);
        check(QStringLiteral("onglet Médias"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        settle(300);
        const QJsonObject audit = uiAudit();
        details.insert(QStringLiteral("longLabels"), audit);
        check(QStringLiteral("des textes sont réellement coupés dans cet état"), audit.value(QStringLiteral("cutContentTexts")).toArray().size() >= 2);
        check(QStringLiteral("chaque texte coupé offre sa version entière au survol"), audit.value(QStringLiteral("cutWithoutFullText")).toArray().isEmpty());
        check(QStringLiteral("aucun libellé de commande coupé"), audit.value(QStringLiteral("cutCommandLabels")).toArray().isEmpty());
        // Le titre du programme : sur sa propre ligne au-dessus du moniteur, entier au survol.
        QQuickItem *heading = nullptr;
        {
            QList<QQuickItem *> items;
            collect(uiItem(QStringLiteral("liveMonitor")), &items);
            for (QQuickItem *candidate : std::as_const(items)) {
                if (candidate->objectName() == QLatin1String("monitorHeading"))
                    heading = candidate;
            }
        }
        // U2 : le titre du moniteur est la scène en une lecture (« Diapo « titre — diapositive » + … ») ; il contient le titre.
        check(QStringLiteral("le moniteur porte le titre long"), heading && heading->property("text").toString().contains(longTitle));
        if (heading && heading->property("truncated").toBool()) {
            uiHover(heading);
            const bool shown = waitFor([&] { return tooltipText().contains(longTitle); }, 2500);
            details.insert(QStringLiteral("tooltip"), tooltipText().left(140));
            check(QStringLiteral("au survol, le titre entier s'affiche"), shown);
            uiHover(uiItem(QStringLiteral("statusBar")));
            settle(200);
        } else {
            details.insert(QStringLiteral("tooltip"), QStringLiteral("titre non coupé à cette largeur"));
        }
        capture(window, QStringLiteral("i23-libelles-longs.png"), &scratch);

        // Fenêtre étroite : mêmes exigences.
        const QSize size = window->size();
        uiResize(1180, 760);
        const QJsonObject narrow = uiAudit();
        details.insert(QStringLiteral("longLabelsNarrow"), narrow);
        check(QStringLiteral("fenêtre étroite : chaque texte coupé offre sa version entière au survol"),
              narrow.value(QStringLiteral("cutWithoutFullText")).toArray().isEmpty());
        check(QStringLiteral("fenêtre étroite : aucun libellé de commande coupé"), narrow.value(QStringLiteral("cutCommandLabels")).toArray().isEmpty());
        check(QStringLiteral("fenêtre étroite : aucune commande ne déborde de sa zone"),
              narrow.value(QStringLiteral("commandsOutsideTheirZone")).toArray().isEmpty());
        // La liste des médias garde sa place : le média au nom long se lit, sur deux lignes.
        {
            const QQuickItem *list = uiItem(QStringLiteral("mediaList"));
            details.insert(QStringLiteral("mediaListHeightNarrow"), list ? list->height() : -1);
            check(QStringLiteral("fenêtre étroite : la liste des médias reste visible, un nom de média s'y lit"),
                  list && list->height() >= 100 && uiShowsText(QStringLiteral("lyne-mire"), QStringLiteral("mediaList")));
        }
        capture(window, QStringLiteral("i24-libelles-longs-etroit.png"), &scratch);
        // Tous les onglets de la bibliothèque, dans cette fenêtre étroite et basse.
        {
            QJsonObject tabs;
            for (const QString &tab : { QStringLiteral("Services"), QStringLiteral("Contenus"), QStringLiteral("Chants"), QStringLiteral("Bible"),
                                        QStringLiteral("Annonces"), QStringLiteral("Titres"), QStringLiteral("Thèmes"), QStringLiteral("Périphériques") }) {
                if (!uiClick(uiButton(tab, QStringLiteral("libraryPanel")))) {
                    check(QStringLiteral("onglet %1").arg(tab), false);
                    continue;
                }
                settle(250);
                const QJsonObject audit = uiAudit();
                QJsonObject kept;
                for (const char *key : { "cutCommandLabels", "cutWithoutFullText", "commandsOutsideTheirZone", "disabledWithoutReason" }) {
                    const QJsonArray found = audit.value(QLatin1String(key)).toArray();
                    if (!found.isEmpty())
                        kept.insert(QLatin1String(key), found);
                }
                if (!kept.isEmpty()) {
                    // Diagnostic : largeur de la zone et de la page d'onglet affichée.
                    const QQuickItem *panel = uiItem(QStringLiteral("libraryPanel"));
                    QList<QQuickItem *> all;
                    collect(const_cast<QQuickItem *>(panel), &all);
                    for (const QQuickItem *item : std::as_const(all)) {
                        if (item->inherits("QQuickStackLayout")) {
                            kept.insert(QStringLiteral("widths"), QStringLiteral("zone %1, pages %2 (implicite %3)")
                                                                     .arg(panel->width()).arg(item->width()).arg(item->implicitWidth()));
                            QStringList pages;
                            for (const QQuickItem *page : item->childItems())
                                pages << QStringLiteral("%1:%2").arg(QString::fromLatin1(page->metaObject()->className()).section(QLatin1Char('_'), 0, 0)).arg(page->implicitWidth());
                            kept.insert(QStringLiteral("pages"), pages.join(QStringLiteral(", ")));
                        }
                    }
                    tabs.insert(tab, kept);
                }
                check(QStringLiteral("fenêtre étroite, onglet %1 : rien de coupé sans recours, rien qui déborde").arg(tab), kept.isEmpty());
            }
            details.insert(QStringLiteral("narrowTabs"), tabs);
            uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel")));
            settle(200);
        }
        uiResize(size.width(), size.height());

        // L'essai rend les noms comme il les a trouvés.
        m_ctx.studio->setItemField(song, QStringLiteral("title"), original);
        if (!assetId.isEmpty()) {
            MediaAsset asset = m_ctx.library->mediaAsset(assetId);
            asset.name = assetName;
            m_ctx.library->saveMedia(asset);
        }
        check(QStringLiteral("retour à l'onglet Chants"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
        settle(300);
    }
    end(QStringLiteral("Interface : libellés longs (titre, média) lisibles, entiers au survol, y compris fenêtre étroite"));

    // --- 6. Noir, Sécurité, effacements ---------------------------------------------------------------------
    begin();
    check(QStringLiteral("Noir"), uiClick(uiItem(QStringLiteral("blackButton"))) && live->isBlack());
    check(QStringLiteral("NOIR affiché sur le moniteur EN DIRECT"), uiShowsText(QStringLiteral("NOIR"), QStringLiteral("liveMonitor")));
    if (live->isBlack())
        check(QStringLiteral("Noir retiré"), uiClick(uiItem(QStringLiteral("blackButton"))) && !live->isBlack());
    check(QStringLiteral("Sécurité"), uiClick(uiItem(QStringLiteral("safetyButton"))) && live->isSafety());
    check(QStringLiteral("SÉCURITÉ affichée sur le moniteur EN DIRECT"), uiShowsText(QStringLiteral("SÉCURITÉ"), QStringLiteral("liveMonitor")));
    capture(window, QStringLiteral("i02-securite.png"), &scratch);
    if (live->isSafety())
        check(QStringLiteral("Sécurité retirée"), uiClick(uiItem(QStringLiteral("safetyButton"))) && !live->isSafety());
    check(QStringLiteral("Effacer le texte"), uiClick(uiItem(QStringLiteral("clearTextButton"))) && live->isTextCleared()
                                                  && uiShowsText(QStringLiteral("TEXTE EFFACÉ"), QStringLiteral("liveMonitor")));
    if (live->isTextCleared())
        check(QStringLiteral("texte rendu"), uiClick(uiItem(QStringLiteral("clearTextButton"))) && !live->isTextCleared());
    check(QStringLiteral("Effacer le média"), uiClick(uiItem(QStringLiteral("clearMediaButton"))) && live->isMediaCleared());
    if (live->isMediaCleared())
        check(QStringLiteral("média rendu"), uiClick(uiItem(QStringLiteral("clearMediaButton"))) && !live->isMediaCleared());
    {
        const int item = live->liveItem();
        check(QStringLiteral("Effacer tout"), uiClick(uiItem(QStringLiteral("clearAllButton"))));
        details.insert(QStringLiteral("onAirAfterClearAll"), live->isOnAir());
        details.insert(QStringLiteral("positionKept"), live->liveItem() == item);
    }
    end(QStringLiteral("Interface : Noir, Sécurité et effacements agissent et s'affichent sur le moniteur EN DIRECT"));

    // --- 7. Vidéo : vignette fidèle à l'antenne, lecture, pause, arrêt ------------------------------------
    begin();
    {
        const int video = indexOfKind(QStringLiteral("media"));
        check(QStringLiteral("clic sur la vidéo dans le déroulé"), video >= 0 && uiClick(uiDelegate(QStringLiteral("rundownList"), video)));
        // La vignette de la zone Édition montre une vraie image de la vidéo (plus une icône de lecture sur fond noir).
        const auto posterReady = [&] {
            QList<QQuickItem *> items;
            collect(uiItem(QStringLiteral("slideGrid")), &items);
            for (const QQuickItem *item : std::as_const(items)) {
                if (item->property("source").toString().startsWith(QLatin1String("image://poster/")) && item->property("status").toInt() == 1
                    && item->isVisible())
                    return true;
            }
            return false;
        };
        // Sur un poste qui ne sait pas tirer une image d'une vidéo, la vignette garde son repère sans image.
        const bool posterUnavailable = native::posterFrame(m_ctx.library->mediaAsset(videoId).path, 64).isNull();
        const bool poster = waitFor(posterReady, posterUnavailable ? 500 : 10000);
        details.insert(QStringLiteral("thumbnailShowsAPictureOfTheVideo"), poster);
        if (posterUnavailable)
            skip(QStringLiteral("Interface : vignette vidéo"), QStringLiteral("ce poste ne sait pas tirer une image d'une vidéo"));
        else
            check(QStringLiteral("la vignette montre une image de la vidéo"), poster);
        settle(300);
        capture(window, QStringLiteral("i03-video-avant-direct.png"), &scratch);

        check(QStringLiteral("« Envoyer en direct » sur la vidéo"), uiClick(uiItem(QStringLiteral("sendLiveButton"))) && live->liveItem() == video);
        check(QStringLiteral("la vidéo se lit à l'antenne"),
              waitFor([&] { return m_ctx.media->isLoaded() && m_ctx.media->stateName() == QLatin1String("playing"); }, 10000));
        waitFor([&] { return m_ctx.media->framesDelivered() >= 3; }, 6000);
        capture(window, QStringLiteral("i04-video-en-direct.png"), &scratch);
        QQuickItem *play = uiItem(QStringLiteral("playButton"));
        check(QStringLiteral("le bouton propose « Pause »"), play && play->isEnabled() && play->property("text").toString() == QLatin1String("Pause"));
        check(QStringLiteral("Pause"), uiClick(play) && waitFor([&] { return m_ctx.media->stateName() == QLatin1String("paused"); }, 3000));
        check(QStringLiteral("le bouton propose « Reprendre »"), play && play->property("text").toString() == QStringLiteral("Reprendre"));
        check(QStringLiteral("Reprendre"), uiClick(play) && waitFor([&] { return m_ctx.media->stateName() == QLatin1String("playing"); }, 3000));
        check(QStringLiteral("Arrêt"), uiClick(uiItem(QStringLiteral("stopButton")))
                                           && waitFor([&] { return m_ctx.media->stateName() == QLatin1String("stopped"); }, 3000));
        const QQuickItem *stop = uiItem(QStringLiteral("stopButton"));
        check(QStringLiteral("« Arrêt » grisé dit que le média est déjà arrêté"),
              stop && !stop->isEnabled() && !stop->property("disabledReason").toString().isEmpty());
        details.insert(QStringLiteral("mediaState"), m_ctx.media->stateName());
        clean(QStringLiteral("vidéo à l'antenne"), uiAudit());
    }
    end(QStringLiteral("Interface : vignette de la vidéo fidèle à l'antenne, lecture, pause et arrêt"));

    // --- Espace Bible : référence à la frappe, navigation, recherche par mots, parcours, antenne --------------
    begin();
    {
        const QVariantMap imported = m_ctx.studio->importBible(QUrl::fromLocalFile(sample(QStringLiteral("bible/exemple.lyne-bible.json"))));
        check(QStringLiteral("traduction d'exemple (texte fictif) importée"), imported.value(QStringLiteral("ok")).toBool());
        check(QStringLiteral("bouton « Bible » de l'en-tête de la zone Édition"), uiClick(uiItem(QStringLiteral("workspace-bible"))));
        const QQuickItem *panel = uiItem(QStringLiteral("biblePanel"));
        check(QStringLiteral("l'espace Bible prend la place de la zone Édition"),
              panel && panel->isVisible() && !uiItem(QStringLiteral("editionPanel"))->isVisible());
        check(QStringLiteral("le déroulé, les moniteurs et la barre de commande restent en place"),
              uiItem(QStringLiteral("rundownPanel"))->isVisible() && uiItem(QStringLiteral("liveMonitor"))->isVisible()
                  && onScreen(uiItem(QStringLiteral("nextButton")), window));

        const auto shown = [&] {
            const QQuickItem *reference = uiItem(QStringLiteral("bibleReference"));
            return reference && reference->isVisible() ? reference->property("text").toString() : QString();
        };
        // Le champ a déjà le curseur : une référence tapée à la va-vite est comprise aussitôt.
        uiType(QStringLiteral("jn 3 16"));
        settle(250);
        details.insert(QStringLiteral("afterTyping"), shown());
        check(QStringLiteral("« jn 3 16 » lu comme Jean 3:16"), shown().startsWith(QStringLiteral("Jean 3:16 ")));
        check(QStringLiteral("la diapositive est prévisualisée"),
              uiItem(QStringLiteral("biblePreview")) && uiItem(QStringLiteral("biblePreview"))->property("count").toInt() == 1);
        check(QStringLiteral("« + verset »"), uiClick(uiItem(QStringLiteral("bibleLongerButton"))) && shown().startsWith(QStringLiteral("Jean 3:16-17")));
        check(QStringLiteral("« Suivant » : les deux versets d'après"),
              uiClick(uiItem(QStringLiteral("bibleNextButton"))) && shown().startsWith(QStringLiteral("Jean 3:18-19")));
        check(QStringLiteral("« Précédent »"), uiClick(uiItem(QStringLiteral("biblePreviousButton"))) && shown().startsWith(QStringLiteral("Jean 3:16-17")));
        check(QStringLiteral("favori"), uiClick(uiItem(QStringLiteral("bibleFavoriteButton")))
                                            && uiItem(QStringLiteral("bibleFavoriteButton"))->property("active").toBool());
        capture(window, QStringLiteral("i10-bible-passage.png"), &scratch);
        // Le texte du passage a la place de se lire : son verset et son contexte tiennent à l'écran.
        details.insert(QStringLiteral("readingHeight"), uiItem(QStringLiteral("bibleReading")) ? uiItem(QStringLiteral("bibleReading"))->height() : 0);
        check(QStringLiteral("le texte du passage a la place de se lire"),
              uiItem(QStringLiteral("bibleReading")) && uiItem(QStringLiteral("bibleReading"))->height() >= 120
                  && uiShowsText(QStringLiteral("Texte fictif pour Jean 3:16"), QStringLiteral("bibleReading"))
                  && uiShowsText(QStringLiteral("Texte fictif pour Jean 3:17"), QStringLiteral("bibleReading")));

        const int before = int(service.items.size());
        check(QStringLiteral("« Ajouter au déroulé »"),
              uiClick(uiItem(QStringLiteral("bibleAddButton"))) && service.items.size() == before + 1
                  && service.items.value(live->selectedItem()).kind == QLatin1String("bible"));
        check(QStringLiteral("l'ajout est confirmé à l'écran"), uiShowsText(QStringLiteral("ajouté au déroulé"), QStringLiteral("biblePanel")));
        // Un seul geste : le passage est placé après ce qui est à l'antenne, et y passe.
        check(QStringLiteral("« Envoyer en direct » en un geste"),
              uiClick(uiItem(QStringLiteral("bibleLiveButton"))) && live->isOnAir() && service.items.size() == before + 2
                  && service.items.value(live->liveItem()).kind == QLatin1String("bible"));
        check(QStringLiteral("le moniteur EN DIRECT montre le passage"), uiShowsText(QStringLiteral("Jean 3:16-17"), QStringLiteral("liveMonitor")));
        // Pendant qu'on est dans la Bible, la régie reste à portée de main.
        check(QStringLiteral("Noir depuis la barre de commande, sans quitter la Bible"), uiClick(uiItem(QStringLiteral("blackButton"))) && live->isBlack());
        if (live->isBlack())
            uiClick(uiItem(QStringLiteral("blackButton")));

        // Des mots au lieu d'une référence : recherche dans le texte, hors du fil de l'interface.
        check(QStringLiteral("effacer la demande"), uiClick(uiButton(QStringLiteral("✕"), QStringLiteral("biblePanel"))));
        uiType(QStringLiteral("fictif romains"));
        const QQuickItem *results = uiItem(QStringLiteral("bibleResults"));
        check(QStringLiteral("des versets sont trouvés par leurs mots"),
              waitFor([&] { return results && results->isVisible() && results->property("count").toInt() > 0; }, 6000));
        const QQuickItem *status = uiItem(QStringLiteral("bibleSearchStatus"));
        details.insert(QStringLiteral("searchStatus"), status ? status->property("text").toString() : QString());
        settle(200);
        capture(window, QStringLiteral("i11-bible-recherche.png"), &scratch);
        check(QStringLiteral("un résultat s'ouvre comme un passage"),
              uiClick(uiListItem(QStringLiteral("bibleResults"), 0)) && shown().startsWith(QStringLiteral("Romains 1:1")));

        // Parcours livre → chapitre → verset.
        check(QStringLiteral("vue « Parcourir »"), uiClick(uiItem(QStringLiteral("bibleView-browse"))));
        check(QStringLiteral("livre"), uiClick(uiButton(QStringLiteral("Psaumes"), QStringLiteral("biblePanel"))));
        check(QStringLiteral("chapitre"), uiClick(uiButton(QStringLiteral("3"), QStringLiteral("biblePanel"))));
        const QQuickItem *verses = uiItem(QStringLiteral("bibleBrowseVerses"));
        check(QStringLiteral("les versets du chapitre sont listés"), waitFor([&] { return verses && verses->property("count").toInt() == 6; }, 2000));
        capture(window, QStringLiteral("i12-bible-parcours.png"), &scratch);
        {
            QQuickItem *row = uiListItem(QStringLiteral("bibleBrowseVerses"), 0);
            const bool visible = onScreen(row, window);
            const bool clicked = uiClick(row);
            details.insert(QStringLiteral("browseVerse"), QStringLiteral("ligne trouvée=%1 visible=%2 clic=%3 affiché=« %4 »")
                .arg(row != nullptr).arg(visible).arg(clicked).arg(shown()));
            check(QStringLiteral("un verset choisi s'ouvre"), clicked && shown().startsWith(QStringLiteral("Psaumes 3:1 ")));
        }
        // Un passage à la référence longue (plusieurs plages, plusieurs chapitres) : elle se lit en entier, sur deux
        // lignes au besoin, et au survol si la place manque encore ; l'élément ajouté garde son titre lisible.
        {
            const QString longReference = QStringLiteral("Romains 1:1-3, 5-7 ; 2:1-4 ; 3:2-5");
            check(QStringLiteral("effacer la demande (passage long)"), uiClick(uiButton(QStringLiteral("✕"), QStringLiteral("biblePanel"))));
            uiType(longReference);
            settle(300);
            details.insert(QStringLiteral("longReference"), shown());
            check(QStringLiteral("une référence longue est comprise"), shown().startsWith(longReference));
            const QQuickItem *reference = uiItem(QStringLiteral("bibleReference"));
            check(QStringLiteral("la référence longue se lit en entier, ou s'offre au survol"),
                  reference && onScreen(reference, window) && (!reference->property("truncated").toBool() || reference->property("offersFullText").toBool()));
            details.insert(QStringLiteral("longReferenceLines"), reference ? reference->property("lineCount").toInt() : 0);
            const int count = int(service.items.size());
            check(QStringLiteral("le passage long s'ajoute au déroulé"), uiClick(uiItem(QStringLiteral("bibleAddButton"))) && service.items.size() == count + 1
                                                                             && service.items.value(live->selectedItem()).title.startsWith(longReference));
            settle(250);
            capture(window, QStringLiteral("i25-bible-passage-long.png"), &scratch);
        }
        // Lisibilité et provenance : la traduction dit sa source et ses conditions ; le texte des diapositives
        // garde la taille du thème (le Text de la sortie ne le réduit pas), et l'espace Bible dit laquelle.
        {
            const QQuickItem *provenance = uiItem(QStringLiteral("bibleProvenance"));
            const QString provenanceText = provenance ? provenance->property("text").toString() : QString();
            details.insert(QStringLiteral("bibleProvenance"), provenanceText);
            check(QStringLiteral("la traduction affiche ses droits, sa source et ses conditions"),
                  provenance && onScreen(provenance, window) && provenanceText.contains(QStringLiteral("Droits"))
                      && provenanceText.contains(QStringLiteral("source")) && provenanceText.contains(QStringLiteral("conditions")));
            const QQuickItem *readability = uiItem(QStringLiteral("bibleReadability"));
            const QString readabilityText = readability ? readability->property("text").toString() : QString();
            details.insert(QStringLiteral("bibleReadability"), readabilityText);
            check(QStringLiteral("l'espace Bible dit la taille réelle du texte"),
                  readabilityText.contains(QStringLiteral(" px ")) && readabilityText.contains(QStringLiteral("Aucune diapositive réduite")));
            QList<QQuickItem *> texts;
            collect(uiItem(QStringLiteral("biblePreview")), &texts);
            int measured = 0;
            int shrunk = 0;
            for (QQuickItem *text : std::as_const(texts)) {
                if (!text->property("plain").isValid() || text->property("plain").toString().isEmpty() || !text->isVisible())
                    continue;
                const QVariant info = text->property("fontInfo");
                const int used = info.canConvert<QJSValue>() ? info.value<QJSValue>().property(QStringLiteral("pixelSize")).toInt()
                                                             : info.toMap().value(QStringLiteral("pixelSize")).toInt();
                const int wanted = text->property("font").value<QFont>().pixelSize();
                ++measured;
                if (used < wanted)
                    ++shrunk;
            }
            details.insert(QStringLiteral("biblePreviewTexts"), QStringLiteral("%1 textes mesurés, %2 réduits").arg(measured).arg(shrunk));
            check(QStringLiteral("les diapositives du passage gardent la taille de texte du thème"), measured >= 2 && shrunk == 0);
        }
        // Reprise : l'inspecteur rouvre le passage sélectionné dans l'espace Bible, et la mise à jour le remplace
        // à sa place, sans ajouter d'élément.
        {
            const int count = int(service.items.size());
            const int selected = live->selectedItem();
            const QQuickItem *scripture = uiItem(QStringLiteral("inspectorScripture"));
            check(QStringLiteral("l'inspecteur montre la fiche du passage"), scripture && scripture->isVisible());
            check(QStringLiteral("« Reprendre… » depuis l'inspecteur"), uiClick(uiItem(QStringLiteral("inspectorBibleEditButton")))
                                                                           && uiItem(QStringLiteral("bibleEditBanner"))
                                                                           && uiItem(QStringLiteral("bibleEditBanner"))->isVisible());
            check(QStringLiteral("effacer la demande (reprise)"), uiClick(uiButton(QStringLiteral("✕"), QStringLiteral("biblePanel"))));
            uiType(QStringLiteral("Romains 1:1-4"));
            settle(300);
            capture(window, QStringLiteral("i35-bible-reprise.png"), &scratch);
            check(QStringLiteral("« Mettre à jour l'élément »"), uiClick(uiItem(QStringLiteral("bibleApplyEditButton")))
                                                                  && service.items.size() == count
                                                                  && service.items.value(selected).title == QLatin1String("Romains 1:1-4")
                                                                  && !uiItem(QStringLiteral("bibleEditBanner"))->isVisible());
            check(QStringLiteral("la mise à jour est confirmée à l'écran"), uiShowsText(QStringLiteral("mis à jour"), QStringLiteral("biblePanel")));
        }
        // Lecture suivie : un clic sur un verset l'envoie à l'antenne ; le passage va au déroulé une seule fois
        // (ou reprend l'élément qui le porte déjà). L'essai rend ensuite le déroulé et l'antenne comme il les a trouvés.
        {
            const int liveItemBefore = live->liveItem();
            const int liveSlideBefore = live->liveSlide();
            const int countBefore = int(service.items.size());
            const auto verseLive = [&](const char *name) {
                QQuickItem *verse = uiItem(QString::fromLatin1(name));
                return verse && verse->property("isLive").toBool();
            };
            check(QStringLiteral("effacer la demande (lecture)"), uiClick(uiButton(QStringLiteral("✕"), QStringLiteral("biblePanel"))));
            uiType(QStringLiteral("Romains 1:1-4"));
            settle(400);
            check(QStringLiteral("« Clic = direct » est allumé"), uiItem(QStringLiteral("bibleClickLiveButton"))
                                                                  && uiItem(QStringLiteral("bibleClickLiveButton"))->property("active").toBool());
            check(QStringLiteral("clic sur le verset 3 : à l'antenne, surligné"), uiClick(uiItem(QStringLiteral("bibleVerse-1-3")))
                                                                                 && (settle(400), verseLive("bibleVerse-1-3"))
                                                                                 && live->liveSlideLabel().contains(QStringLiteral("1:3"))
                                                                                 && int(service.items.size()) <= countBefore + 1);
            const int readingItem = live->liveItem();
            const int countAfterFirst = int(service.items.size());
            check(QStringLiteral("clic sur le verset 1 : à l'antenne, même élément, rien d'ajouté"),
                  uiClick(uiItem(QStringLiteral("bibleVerse-1-1"))) && (settle(400), verseLive("bibleVerse-1-1"))
                      && !verseLive("bibleVerse-1-3") && live->liveItem() == readingItem && int(service.items.size()) == countAfterFirst);
            details.insert(QStringLiteral("clickLiveSlide"), live->liveSlideLabel());
            capture(window, QStringLiteral("i44-bible-clic-direct.png"), &scratch);
            // Désactivé : un clic ouvre le verset seul, sans rien envoyer.
            const QString before = live->liveSlideLabel();
            check(QStringLiteral("« Clic = direct » éteint"), uiClick(uiItem(QStringLiteral("bibleClickLiveButton")))
                                                              && !uiItem(QStringLiteral("bibleClickLiveButton"))->property("active").toBool());
            const bool clickedOff = uiClick(uiItem(QStringLiteral("bibleVerse-1-2")));
            settle(400);
            details.insert(QStringLiteral("clickOff"), QStringLiteral("clic %1 ; à l'antenne « %2 » (avant « %3 ») ; éléments %4 (avant %5) ; demande « %6 »")
                .arg(clickedOff).arg(live->liveSlideLabel(), before).arg(service.items.size()).arg(countAfterFirst)
                .arg(uiItem(QStringLiteral("bibleField")) ? uiItem(QStringLiteral("bibleField"))->property("text").toString() : QString()));
            check(QStringLiteral("éteint : le clic ouvre le verset sans l'envoyer"), clickedOff && live->liveSlideLabel() == before
                                                                                    && int(service.items.size()) == countAfterFirst
                                                                                    && uiItem(QStringLiteral("bibleField"))->property("text").toString().endsWith(QStringLiteral("1:2")));
            check(QStringLiteral("« Clic = direct » rallumé"), uiClick(uiItem(QStringLiteral("bibleClickLiveButton")))
                                                               && uiItem(QStringLiteral("bibleClickLiveButton"))->property("active").toBool());
            // En bandeau : le verset passe par-dessus la base, qui reste ; « Bandeau ✕ » (barre) le retire.
            const int baseBefore = live->liveItem();
            // Le passage entier, comme au premier clic : son élément du déroulé est repris, rien n'est ajouté.
            check(QStringLiteral("passage entier retapé"), uiClick(uiButton(QStringLiteral("✕"), QStringLiteral("biblePanel"))));
            uiType(QStringLiteral("Romains 1:1-4"));
            settle(400);
            check(QStringLiteral("« Plein écran » → « En bandeau »"), uiClick(uiItem(QStringLiteral("bibleTargetButton")))
                                                                     && uiItem(QStringLiteral("bibleTargetButton"))->property("active").toBool());
            check(QStringLiteral("en bandeau : clic sur le verset 2, la base reste, le verset est surligné"),
                  uiClick(uiItem(QStringLiteral("bibleVerse-1-2"))) && (settle(400), live->bandItem() == readingItem)
                      && live->liveItem() == baseBefore && verseLive("bibleVerse-1-2") && int(service.items.size()) == countAfterFirst);
            check(QStringLiteral("« Bandeau ✕ » paraît dans la barre"), uiItem(QStringLiteral("bandButton"))->isVisible());
            capture(window, QStringLiteral("i48-bible-bandeau.png"), &scratch);
            check(QStringLiteral("« Bandeau ✕ » le retire"), uiClick(uiItem(QStringLiteral("bandButton")))
                                                            && (settle(300), live->bandItem() < 0 && !uiItem(QStringLiteral("bandButton"))->isVisible()));
            check(QStringLiteral("retour au plein écran"), uiClick(uiItem(QStringLiteral("bibleTargetButton")))
                                                          && !uiItem(QStringLiteral("bibleTargetButton"))->property("active").toBool());
            // Remise en état pour la suite du parcours.
            if (int(service.items.size()) > countBefore)
                m_ctx.studio->removeItem(readingItem);
            if (liveItemBefore >= 0)
                live->goTo(liveItemBefore, liveSlideBefore);
            check(QStringLiteral("déroulé et antenne remis comme avant"), int(service.items.size()) == countBefore && live->liveItem() == liveItemBefore);
        }
        clean(QStringLiteral("espace Bible"), uiAudit());
        check(QStringLiteral("retour à la zone Édition"), uiClick(uiItem(QStringLiteral("workspace-edition")))
                                                             && uiItem(QStringLiteral("editionPanel"))->isVisible());
    }
    end(QStringLiteral("Interface : espace Bible — référence à la frappe, navigation, mots, parcours, antenne en un geste, verset envoyé d'un clic, "
                       "en plein écran ou en bandeau par-dessus la base"));

    // --- Titres animés : modèle, aperçu qui se joue, ajout, antenne, animations coupées --------------------
    begin();
    {
        // La couche d'une vue qui joue les mouvements, et où en est son horloge.
        const auto playingLayer = [&](const QString &view) -> QQuickItem * {
            QList<QQuickItem *> items;
            collect(uiItem(view), &items);
            for (QQuickItem *item : std::as_const(items)) {
                if (item->property("animated").toBool() && item->property("motionMs").isValid() && item->property("motionClock").isValid())
                    return item;
            }
            return nullptr;
        };
        const auto playsThrough = [&](const QString &view) {
            QQuickItem *layer = playingLayer(view);
            const int total = layer ? layer->property("motionMs").toInt() : 0;
            bool middle = false;
            const bool finished = waitFor([&] {
                const double clock = layer->property("motionClock").toDouble();
                middle = middle || (clock > 0 && clock < total);
                return clock >= total;
            }, total + 4000);
            return layer && total > 0 && middle && finished;
        };

        check(QStringLiteral("onglet Titres"), uiClick(uiButton(QStringLiteral("Titres"), QStringLiteral("libraryPanel"))));
        QQuickItem *box = uiItem(QStringLiteral("titleTemplateBox"));
        check(QStringLiteral("les modèles de Lyne sont proposés"), box && box->isVisible() && box->property("count").toInt() >= 8);
        // Le modèle « Bandeau » est choisi dans la liste.
        if (box) {
            box->setProperty("currentIndex", 2);
            QMetaObject::invokeMethod(box, "activated", Q_ARG(int, 2));
        }
        settle(60);
        check(QStringLiteral("l'aperçu joue l'animation du modèle"), playsThrough(QStringLiteral("titlePreview")));

        // Saisir le nom : l'aperçu se met à jour sans rejouer l'animation.
        check(QStringLiteral("champ « Nom »"), uiClick(uiItem(QStringLiteral("titleField-name"))));
        uiType(QStringLiteral("Awa Koné"));
        settle(200);
        QQuickItem *preview = playingLayer(QStringLiteral("titlePreview"));
        check(QStringLiteral("taper un texte ne relance pas l'animation"),
              preview && preview->property("motionClock").toDouble() >= preview->property("motionMs").toInt());
        check(QStringLiteral("l'aperçu montre le texte saisi"), uiShowsText(QStringLiteral("Awa Koné"), QStringLiteral("titlePreview")));
        // Rejouer, et saisir l'instant.
        check(QStringLiteral("« Rejouer l'animation »"), uiClick(uiItem(QStringLiteral("titleReplayButton"))));
        capture(window, QStringLiteral("i13-titre-apercu-anime.png"), &scratch);
        check(QStringLiteral("l'animation rejoue jusqu'au bout"), playsThrough(QStringLiteral("titlePreview")));

        const int before = int(service.items.size());
        check(QStringLiteral("« Ajouter au déroulé »"),
              uiClick(uiItem(QStringLiteral("addTitleButton"))) && service.items.size() == before + 1
                  && service.items.value(live->selectedItem()).kind == QLatin1String("title")
                  && service.items.value(live->selectedItem()).title == QStringLiteral("Awa Koné"));
        // À l'antenne : le moniteur EN DIRECT joue l'entrée du titre.
        check(QStringLiteral("« Envoyer en direct »"), uiClick(uiItem(QStringLiteral("sendLiveButton")))
                                                           && service.items.value(live->liveItem()).kind == QLatin1String("title"));
        check(QStringLiteral("le moniteur EN DIRECT joue l'animation"), playsThrough(QStringLiteral("liveMonitor")));
        capture(window, QStringLiteral("i14-titre-en-direct.png"), &scratch);

        // L'opérateur coupe les animations : tout s'affiche en place, et « Rejouer » dit pourquoi il est grisé.
        QQuickItem *motion = uiItem(QStringLiteral("motionButton"));
        check(QStringLiteral("commande « Animations »"), uiClick(motion) && motion->property("text").toString() == QStringLiteral("Immobiles"));
        QQuickItem *replay = uiItem(QStringLiteral("titleReplayButton"));
        check(QStringLiteral("animations coupées : l'aperçu est immobile, en place"),
              playingLayer(QStringLiteral("titlePreview")) && playingLayer(QStringLiteral("titlePreview"))->property("motionClock").toDouble() < 0
                  && uiShowsText(QStringLiteral("Awa Koné"), QStringLiteral("titlePreview")));
        check(QStringLiteral("« Rejouer » grisé dit pourquoi"), replay && !replay->isEnabled()
                                                                    && replay->property("disabledReason").toString().contains(QStringLiteral("désactivées")));
        check(QStringLiteral("animations réactivées"), uiClick(motion) && motion->property("text").toString() == QStringLiteral("Animations"));

        // Zones de sécurité sur les aperçus.
        check(QStringLiteral("zones de sécurité affichées"), uiClick(uiItem(QStringLiteral("safeZonesButton")))
                                                                 && uiItem(QStringLiteral("safeZonesButton"))->property("active").toBool());
        capture(window, QStringLiteral("i15-zones-de-securite.png"), &scratch);
        check(QStringLiteral("zones de sécurité retirées"), uiClick(uiItem(QStringLiteral("safeZonesButton")))
                                                                && !uiItem(QStringLiteral("safeZonesButton"))->property("active").toBool());
        clean(QStringLiteral("onglet Titres"), uiAudit());
        check(QStringLiteral("retour à l'onglet Chants"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
    }
    end(QStringLiteral("Interface : titres animés — modèle, aperçu joué, ajout, antenne, animations coupées, zones de sécurité"));

    // --- Contenus : recherche unifiée, favoris, mots-clés, élément gardé puis réutilisé ---------------------
    begin();
    {
        const QQuickItem *list = nullptr;
        const auto rows = [&] { return list ? list->property("count").toInt() : -1; };
        const auto buttonIn = [&](QQuickItem *root, const QString &text) -> QQuickItem * {
            QList<QQuickItem *> items;
            collect(root, &items);
            for (QQuickItem *item : std::as_const(items)) {
                if (isButton(item) && item->property("text").toString() == text && onScreen(item, window))
                    return item;
            }
            return nullptr;
        };
        const auto erase = [&](int characters) {
            for (int i = 0; i < characters; ++i) {
                QKeyEvent press(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &press);
                QKeyEvent release(QEvent::KeyRelease, Qt::Key_Backspace, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &release);
            }
            settle(150);
        };

        check(QStringLiteral("onglet Contenus"), uiClick(uiButton(QStringLiteral("Contenus"), QStringLiteral("libraryPanel"))));
        list = uiItem(QStringLiteral("contentList"));
        check(QStringLiteral("chants, médias et modèles au même endroit"), rows() >= 11);   // 1 chant, 2 médias, 8 modèles
        // Recherche dans les paroles, sans accents.
        check(QStringLiteral("champ de recherche"), uiClick(uiItem(QStringLiteral("contentSearch"))));
        uiType(QStringLiteral("eveillent doucement"));
        settle(200);
        check(QStringLiteral("un chant retrouvé par ses paroles"), rows() == 1);
        QQuickItem *row = uiListItem(QStringLiteral("contentList"), 0);
        check(QStringLiteral("favori posé d'un clic"), uiClick(buttonIn(row, QStringLiteral("☆"))));
        erase(19);
        check(QStringLiteral("filtre « Favoris »"), uiClick(uiItem(QStringLiteral("contentFavoritesButton"))) && rows() == 1);
        // Mots-clés : saisis sur la fiche, ils deviennent des filtres.
        check(QStringLiteral("la ligne se sélectionne"), uiClick(uiListItem(QStringLiteral("contentList"), 0))
                                                             && uiItem(QStringLiteral("contentTagsField"))->isVisible());
        check(QStringLiteral("champ des mots-clés"), uiClick(uiItem(QStringLiteral("contentTagsField"))));
        uiType(QStringLiteral("louange, matin"));
        {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release);
        }
        settle(200);
        check(QStringLiteral("les mots-clés deviennent des filtres"), uiButton(QStringLiteral("#louange 1"), QStringLiteral("libraryPanel")) != nullptr);
        check(QStringLiteral("filtre « Favoris » retiré"), uiClick(uiItem(QStringLiteral("contentFavoritesButton"))) && rows() >= 11);
        capture(window, QStringLiteral("i16-contenus.png"), &scratch);

        // Garder un élément du déroulé (le bandeau), puis le réutiliser.
        const int title = indexOfKind(QStringLiteral("title"));
        check(QStringLiteral("le bandeau est sélectionné dans le déroulé"), title >= 0 && uiClick(uiDelegate(QStringLiteral("rundownList"), title)));
        check(QStringLiteral("« Garder »"), uiClick(uiItem(QStringLiteral("keepItemButton"))));
        const QQuickItem *notice = uiItem(QStringLiteral("noticeBanner"));
        check(QStringLiteral("l'opérateur est prévenu que l'élément est gardé"),
              notice && notice->isVisible() && notice->property("message").toString().contains(QStringLiteral("gardé")));
        check(QStringLiteral("filtre « Gardés »"), uiClick(uiItem(QStringLiteral("contentKind-item"))) && rows() == 1);
        const int before = int(service.items.size());
        check(QStringLiteral("l'élément gardé s'ajoute au déroulé d'un clic"),
              uiClick(buttonIn(uiListItem(QStringLiteral("contentList"), 0), QStringLiteral("+"))) && service.items.size() == before + 1
                  && service.items.value(live->selectedItem()).kind == QLatin1String("title"));
        // Un chant ne se « garde » pas : il est déjà dans la bibliothèque, et le bouton le dit.
        const int song = indexOfKind(QStringLiteral("song"));
        uiClick(uiDelegate(QStringLiteral("rundownList"), song));
        const QQuickItem *keep = uiItem(QStringLiteral("keepItemButton"));
        check(QStringLiteral("« Garder » grisé sur un chant dit pourquoi"),
              keep && !keep->isEnabled() && keep->property("disabledReason").toString().contains(QStringLiteral("déjà")));
        check(QStringLiteral("retour à « Tout »"), uiClick(uiItem(QStringLiteral("contentKind-all"))));
        clean(QStringLiteral("onglet Contenus"), uiAudit());
        check(QStringLiteral("retour à l'onglet Chants"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
    }
    end(QStringLiteral("Interface : contenus — recherche unifiée, favoris, mots-clés, élément gardé puis réutilisé"));

    // --- Scène et fonds : déplacer et redimensionner un objet à la souris, changer le fond, annuler ----------
    begin();
    {
        const int title = indexOfKind(QStringLiteral("title"));
        check(QStringLiteral("le bandeau est sélectionné"), title >= 0 && uiClick(uiDelegate(QStringLiteral("rundownList"), title)));
        check(QStringLiteral("sa diapositive est sélectionnée"), uiClick(uiDelegate(QStringLiteral("slideGrid"), 0)) && live->selectedSlide() == 0);
        const auto stored = [&](int object) {
            return service.items.value(title).slides.value(0).content.value(QStringLiteral("objects")).toArray().at(object).toObject();
        };
        const auto background = [&] {
            return service.items.value(title).slides.value(0).content.value(QStringLiteral("background")).toObject();
        };
        const int objects = int(service.items.value(title).slides.value(0).content.value(QStringLiteral("objects")).toArray().size());

        check(QStringLiteral("« Scène »"), uiClick(uiItem(QStringLiteral("sceneButton"))) && uiItem(QStringLiteral("sceneEditor"))->isVisible());
        const QQuickItem *canvas = uiItem(QStringLiteral("sceneCanvas"));
        check(QStringLiteral("la scène montre la diapositive en grand"), canvas && canvas->width() > 300);
        // Le nom (dernier objet) : glissé vers le haut et la droite.
        const int name = objects - 1;
        const QJsonObject before = stored(name);
        QQuickItem *frame = uiItem(QStringLiteral("sceneObject-%1").arg(name));
        check(QStringLiteral("l'objet se saisit et se déplace à la souris"), uiDrag(frame, 90, -70));
        const QJsonObject moved = stored(name);
        details.insert(QStringLiteral("moved"), QStringLiteral("x %1 → %2 ; y %3 → %4").arg(before.value("x").toDouble()).arg(moved.value("x").toDouble())
                                                    .arg(before.value("y").toDouble()).arg(moved.value("y").toDouble()));
        check(QStringLiteral("son nouvel emplacement est enregistré"),
              moved.value("x").toDouble() > before.value("x").toDouble() + 0.02 && moved.value("y").toDouble() < before.value("y").toDouble() - 0.02
                  && qAbs(moved.value("w").toDouble() - before.value("w").toDouble()) < 0.0001);
        // Sa poignée : l'objet s'agrandit.
        check(QStringLiteral("l'objet saisi dans la scène est celui que retouche l'inspecteur"),
              uiItem(QStringLiteral("inspectorPanel"))->property("selectedObjectId").toString() == before.value(QStringLiteral("id")).toString());
        QQuickItem *handle = uiItem(QStringLiteral("sceneHandle-%1").arg(name));
        check(QStringLiteral("la poignée redimensionne l'objet"), uiDrag(handle, 60, 30)
                                                                      && stored(name).value("w").toDouble() > moved.value("w").toDouble() + 0.01
                                                                      && stored(name).value("h").toDouble() > moved.value("h").toDouble() + 0.01);
        capture(window, QStringLiteral("i17-scene.png"), &scratch);
        // Annuler deux fois : l'objet retrouve sa place et sa taille.
        check(QStringLiteral("les deux retouches s'annulent"), m_ctx.studio->undo() && m_ctx.studio->undo()
                                                                   && qAbs(stored(name).value("x").toDouble() - before.value("x").toDouble()) < 0.0001
                                                                   && qAbs(stored(name).value("w").toDouble() - before.value("w").toDouble()) < 0.0001);
        check(QStringLiteral("« + Forme » ajoute un objet à la scène"),
              uiClick(uiItem(QStringLiteral("addShapeObjectButton")))
                  && service.items.value(title).slides.value(0).content.value(QStringLiteral("objects")).toArray().size() == objects + 1);
        const auto count = [&] { return int(service.items.value(title).slides.value(0).content.value(QStringLiteral("objects")).toArray().size()); };
        // Amène un élément dans la partie visible de sa zone qui défile, comme à la molette.
        const auto scrollTo = [&](QQuickItem *target) {
            for (QQuickItem *parent = target ? target->parentItem() : nullptr; parent; parent = parent->parentItem()) {
                if (!parent->inherits("QQuickFlickable"))
                    continue;
                if (QQuickItem *content = parent->property("contentItem").value<QQuickItem *>())
                    parent->setProperty("contentY", qMax(0.0, target->mapToItem(content, QPointF(0, 0)).y() - parent->height() / 2));
                break;
            }
            settle(200);
            return target;
        };
        // Un texte présent dans une zone, même recouvert par un cadre de la scène.
        const auto textPresent = [&](const QString &text, const QString &within) {
            QList<QQuickItem *> items;
            collect(uiItem(within), &items);
            for (const QQuickItem *item : std::as_const(items)) {
                if (item->inherits("QQuickText") && item->isVisible() && item->property("text").toString().contains(text))
                    return true;
            }
            return false;
        };
        // Une ligne de liste par son titre.
        const auto rowTitled = [&](const QString &list, const QString &rowTitle) -> QQuickItem * {
            QList<QQuickItem *> items;
            collect(uiItem(list), &items);
            for (QQuickItem *item : std::as_const(items)) {
                if (item->property("title").toString() == rowTitle && item->isVisible())
                    return item;
            }
            return nullptr;
        };
        const auto press = [&](int key, Qt::KeyboardModifiers modifiers) {
            QKeyEvent down(QEvent::KeyPress, key, modifiers);
            QCoreApplication::sendEvent(window, &down);
            QKeyEvent up(QEvent::KeyRelease, key, modifiers);
            QCoreApplication::sendEvent(window, &up);
            settle(250);
        };
        check(QStringLiteral("« Dupliquer » (inspecteur) copie l'objet choisi"),
              uiClick(scrollTo(uiItem(QStringLiteral("duplicateObjectButton")))) && count() == objects + 2);
        // La copie est choisie ; un clic sur elle dans la scène, puis Suppr la retire.
        check(QStringLiteral("clic sur la copie dans la scène"), uiClick(uiItem(QStringLiteral("sceneObject-%1").arg(objects + 1))));
        press(Qt::Key_Delete, Qt::NoModifier);
        check(QStringLiteral("Suppr retire l'objet choisi"), count() == objects + 1);
        // Suppr a laissé la scène sans objet choisi : on choisit la forme, puis ⌘D.
        check(QStringLiteral("clic sur la forme dans la scène"), uiClick(uiItem(QStringLiteral("sceneObject-%1").arg(objects))));
        press(Qt::Key_D, Qt::ControlModifier);
        check(QStringLiteral("⌘D duplique l'objet choisi"), count() == objects + 2);
        check(QStringLiteral("Annuler rend la diapositive d'avant"), m_ctx.studio->undo() && count() == objects + 1);
        // Une vidéo de la bibliothèque, posée comme objet.
        check(QStringLiteral("onglet Médias (vidéo)"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        settle(250);
        {
            QString videoName;
            const QList<MediaAsset> assets = m_ctx.library->media();
            for (const MediaAsset &asset : assets) {
                if (asset.kind == QLatin1String("video") && asset.exists())
                    videoName = asset.name;
            }
            check(QStringLiteral("la vidéo d'essai est choisie dans la liste"),
                  !videoName.isEmpty() && uiClick(scrollTo(rowTitled(QStringLiteral("mediaList"), videoName))));
            check(QStringLiteral("« Poser sur la diapositive » ajoute la vidéo à la scène"),
                  uiClick(scrollTo(uiItem(QStringLiteral("mediaAsObjectButton")))) && count() == objects + 2
                      && m_ctx.studio->slideHasPlayableMedia(title, 0));
            settle(400);
            check(QStringLiteral("la scène montre la vidéo par son image fixe et sa durée"),
                  textPresent(QStringLiteral("Vidéo · 0:04"), QStringLiteral("sceneEditor")));
            const QQuickItem *again = uiItem(QStringLiteral("mediaAsObjectButton"));
            check(QStringLiteral("une seconde vidéo est refusée, avec la raison"),
                  again && !again->isEnabled() && again->property("disabledReason").toString().contains(QStringLiteral("qu'un lecteur")));
            capture(window, QStringLiteral("i28-scene-video.png"), &scratch);
            check(QStringLiteral("la vidéo se retire avec Suppr"),
                  uiClick(uiItem(QStringLiteral("sceneObject-%1").arg(objects + 1))) && (press(Qt::Key_Delete, Qt::NoModifier), count() == objects + 1));
            check(QStringLiteral("retour à l'onglet Chants (scène)"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
        }

        // Le fond : un dégradé propre à la diapositive, puis assombri.
        check(QStringLiteral("fond « Dégradé »"), uiClick(uiItem(QStringLiteral("backgroundGradientButton")))
                                                      && background().value(QStringLiteral("type")).toString() == QLatin1String("gradient"));
        // Le champ est plus bas dans l'inspecteur : on fait défiler jusqu'à lui, comme à la molette.
        if (QQuickItem *dim = uiItem(QStringLiteral("backgroundDimField"))) {
            for (QQuickItem *parent = dim->parentItem(); parent; parent = parent->parentItem()) {
                if (!parent->inherits("QQuickFlickable"))
                    continue;
                QQuickItem *content = parent->property("contentItem").value<QQuickItem *>();
                if (content)
                    parent->setProperty("contentY", qMax(0.0, dim->mapToItem(content, QPointF(0, 0)).y() - parent->height() / 2));
                break;
            }
            settle(200);
        }
        check(QStringLiteral("champ « Assombrir »"), uiClick(uiItem(QStringLiteral("backgroundDimField"))));
        uiType(QStringLiteral("4"));
        {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release);
        }
        settle(200);
        details.insert(QStringLiteral("dim"), background().value(QStringLiteral("dim")).toDouble());
        check(QStringLiteral("le fond est assombri"), background().value(QStringLiteral("dim")).toDouble() > 0.0);
        const QQuickItem *media = uiItem(QStringLiteral("backgroundMediaButton"));
        check(QStringLiteral("« Média » grisé dit comment choisir le média"),
              media && !media->isEnabled() && media->property("disabledReason").toString().contains(QStringLiteral("onglet Médias")));
        capture(window, QStringLiteral("i18-fond-degrade.png"), &scratch);
        check(QStringLiteral("retour au fond du thème"), uiClick(uiItem(QStringLiteral("backgroundThemeButton")))
                                                             && background().value(QStringLiteral("type")).toString() == QLatin1String("theme"));
        clean(QStringLiteral("scène"), uiAudit());
        check(QStringLiteral("retour aux vignettes"), uiClick(uiItem(QStringLiteral("sceneButton"))) && uiItem(QStringLiteral("slideGrid"))->isVisible());
    }
    end(QStringLiteral("Interface : scène — objet déplacé et redimensionné à la souris, annulation, fond dégradé et assombri"));

    // --- Médias : fiche, dossier, aperçu hors antenne, liste de lecture, mise à l'échelle, lecture -------------
    begin();
    {
        MediaEngine *preview = m_ctx.preview;
        const auto scrollTo = [&](QQuickItem *target) {
            for (QQuickItem *parent = target ? target->parentItem() : nullptr; parent; parent = parent->parentItem()) {
                if (!parent->inherits("QQuickFlickable"))
                    continue;
                if (QQuickItem *content = parent->property("contentItem").value<QQuickItem *>())
                    parent->setProperty("contentY", qMax(0.0, target->mapToItem(content, QPointF(0, 0)).y() - parent->height() / 3));
                break;
            }
            settle(200);
            return target;
        };
        const auto rowTitled = [&](const QString &list, const QString &rowTitle) -> QQuickItem * {
            QList<QQuickItem *> items;
            collect(uiItem(list), &items);
            for (QQuickItem *item : std::as_const(items)) {
                if (item->property("title").toString() == rowTitle && item->isVisible())
                    return item;
            }
            return nullptr;
        };
        const auto enter = [&] {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release);
            settle(300);
        };
        QString videoName;
        QString videoId;
        for (const MediaAsset &asset : m_ctx.library->media()) {
            if (asset.kind == QLatin1String("video") && asset.exists()) {
                videoName = asset.name;
                videoId = asset.id;
            }
        }
        check(QStringLiteral("onglet Médias (bibliothèque)"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        settle(600);
        // Vignettes : la vraie image de la vidéo, chargée dans sa ligne.
        {
            QQuickItem *row = rowTitled(QStringLiteral("mediaList"), videoName);
            bool thumbnailReady = false;
            QList<QQuickItem *> items;
            collect(row, &items);
            QString thumbnailState;
            waitFor([&] {
                for (const QQuickItem *item : std::as_const(items)) {
                    if (item->objectName() != QLatin1String("rowThumbnail"))
                        continue;
                    thumbnailState = QStringLiteral("statut %1, source %2").arg(item->property("status").toInt())
                                         .arg(item->property("source").toString().left(60));
                    if (item->property("status").toInt() == 1 /* Image.Ready */)
                        thumbnailReady = true;
                }
                return thumbnailReady;
            }, 8000);
            details.insert(QStringLiteral("thumbnail"), thumbnailState);
            check(QStringLiteral("la ligne de la vidéo montre sa vignette"), row && thumbnailReady);
            // L'onglet Médias défile : la ligne est amenée en vue dans l'onglet (pas seulement dans sa liste).
            if (QQuickItem *tab = uiItem(QStringLiteral("mediaTabScroller")); tab && row) {
                if (QQuickItem *content = tab->property("contentItem").value<QQuickItem *>()) {
                    const double maxY = qMax(0.0, tab->property("contentHeight").toDouble() - tab->height());
                    tab->setProperty("contentY", qBound(0.0, row->mapToItem(content, QPointF(0, 0)).y() - tab->height() / 3, maxY));
                    settle(200);
                }
            }
            check(QStringLiteral("la vidéo est choisie"), uiClick(row));
            // Composition en direct : épingler la vidéo en fond, voir l'état dans la barre, puis la détacher.
            {
                QQuickItem *pin = scrollTo(uiItem(QStringLiteral("mediaPinButton")));
                check(QStringLiteral("« Épingler en fond du direct »"), uiClick(pin) && !live->pinnedBackground().isEmpty()
                                                                         && pin->property("active").toBool());
                QQuickItem *unpin = uiItem(QStringLiteral("unpinBackgroundButton"));
                check(QStringLiteral("la barre montre « Fond épinglé ✕ »"), unpin && unpin->isVisible());
                check(QStringLiteral("« Fond épinglé ✕ » détache le fond"), uiClick(unpin) && live->pinnedBackground().isEmpty()
                                                                             && !uiItem(QStringLiteral("unpinBackgroundButton"))->isVisible());
            }
        }
        // Fiche : ce que le poste sait du fichier.
        settle(300);
        const QQuickItem *sheet = uiItem(QStringLiteral("mediaSheet"));
        details.insert(QStringLiteral("sheetState"), uiItem(QStringLiteral("mediaSheetState")) ? uiItem(QStringLiteral("mediaSheetState"))->property("text").toString() : QString());
        check(QStringLiteral("fiche : durée, dimensions, codecs, fichier, état"),
              sheet && sheet->isVisible() && uiShowsText(QStringLiteral("0:04"), QStringLiteral("mediaSheet"))
                  && uiShowsText(QStringLiteral("1280 × 720"), QStringLiteral("mediaSheet")) && uiShowsText(QStringLiteral("h264"), QStringLiteral("mediaSheet"))
                  && uiItem(QStringLiteral("mediaSheetState"))->property("text").toString().startsWith(QStringLiteral("Présent")));
        // Dossier : rangé, puis filtré.
        check(QStringLiteral("champ « Dossier »"), uiClick(scrollTo(uiItem(QStringLiteral("mediaFolderField")))));
        uiType(QStringLiteral("Annonces vidéo"));
        enter();
        check(QStringLiteral("le média est rangé dans son dossier"), m_ctx.library->mediaAsset(videoId).folder == QStringLiteral("Annonces vidéo")
                                                                          && m_ctx.studio->mediaFolders().contains(QStringLiteral("Annonces vidéo")));
        m_ctx.studio->setMediaFolder(QStringLiteral("Annonces vidéo"));
        settle(300);
        check(QStringLiteral("filtre par dossier : seul ce média reste dans la liste"), m_ctx.studio->media()->count() == 1);
        m_ctx.studio->setMediaFolder(QString());
        settle(300);
        // Aperçu hors antenne : le lecteur d'aperçu joue, le direct ne bouge pas, le son reste coupé.
        const QUrl programBefore = m_ctx.media->source();
        check(QStringLiteral("« Aperçu »"), uiClick(scrollTo(uiItem(QStringLiteral("previewPlayButton")))));
        const bool previewPlays = waitFor([&] { return preview->isPlaying() && preview->framesDelivered() >= 5; }, 8000);
        details.insert(QStringLiteral("previewFrames"), int(preview->framesDelivered()));
        check(QStringLiteral("l'aperçu joue la vidéo, hors antenne"), previewPlays && preview->isMuted()
                                                                         && uiShowsText(QStringLiteral("APERÇU · HORS ANTENNE"), QStringLiteral("mediaPreview")));
        check(QStringLiteral("l'aperçu ne touche pas au direct"), m_ctx.media->source() == programBefore);
        capture(window, QStringLiteral("i29-media-fiche-apercu.png"), &scratch);
        check(QStringLiteral("« Pause » de l'aperçu"), uiClick(uiItem(QStringLiteral("previewPlayButton"))) && !preview->isPlaying());
        // Liste de lecture : créée, garnie depuis la fiche, ajoutée au déroulé d'un geste, annulée d'un geste.
        check(QStringLiteral("onglet Listes"), uiClick(uiButton(QStringLiteral("Listes"), QStringLiteral("libraryPanel"))));
        check(QStringLiteral("nom de la nouvelle liste"), uiClick(uiItem(QStringLiteral("playlistNameField"))));
        uiType(QStringLiteral("Avant le culte"));
        check(QStringLiteral("« Créer »"), uiClick(uiItem(QStringLiteral("createPlaylistButton"))) && m_ctx.studio->playlists().size() == 1);
        check(QStringLiteral("retour aux Médias"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        settle(300);
        check(QStringLiteral("« Ajouter à la liste »"), uiClick(scrollTo(uiItem(QStringLiteral("addToPlaylistButton"))))
                                                          && m_ctx.studio->playlists().first().toMap().value(QStringLiteral("count")).toInt() == 1);
        check(QStringLiteral("onglet Listes (bis)"), uiClick(uiButton(QStringLiteral("Listes"), QStringLiteral("libraryPanel"))));
        const int itemsBefore = int(service.items.size());
        check(QStringLiteral("« Ajouter au déroulé, enchaînée »"), uiClick(uiItem(QStringLiteral("playlistToRundownButton")))
                                                                       && service.items.size() == itemsBefore + 2);
        capture(window, QStringLiteral("i30-listes.png"), &scratch);
        check(QStringLiteral("la liste ajoutée s'annule d'un geste"), m_ctx.studio->undo() && service.items.size() == itemsBefore);
        // Mise à l'échelle et lecture : un élément vidéo du déroulé, réglé dans l'inspecteur.
        const int videoItem = indexOfKind(QStringLiteral("media"));
        check(QStringLiteral("l'élément vidéo est choisi"), videoItem >= 0 && uiClick(uiDelegate(QStringLiteral("rundownList"), videoItem)));
        settle(400);
        QQuickItem *fitBox = scrollTo(uiItem(QStringLiteral("backgroundFitBox")));
        check(QStringLiteral("mode « Remplir avec flou »"), uiClick(fitBox) && (settle(250), uiClick(uiButton(QStringLiteral("Remplir avec flou : entier sur fond flouté")))));
        settle(300);
        const auto bgOf = [&](int item) { return service.items.value(item).slides.value(0).content.value(QStringLiteral("background")).toObject(); };
        check(QStringLiteral("le mode choisi est enregistré dans le service"), bgOf(videoItem).value(QStringLiteral("fit")).toString() == QLatin1String("blur"));
        check(QStringLiteral("champ « Zoom »"), uiClick(scrollTo(uiItem(QStringLiteral("backgroundZoomField")))));
        for (int i = 0; i < 4; ++i) {
            QKeyEvent back(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &back);
        }
        uiType(QStringLiteral("150"));
        enter();
        details.insert(QStringLiteral("zoomStored"), bgOf(videoItem).value(QStringLiteral("zoom")).toDouble());
        check(QStringLiteral("le zoom est enregistré"), bgOf(videoItem).value(QStringLiteral("zoom")).toDouble() == 1.5);
        check(QStringLiteral("« Recentrer »"), uiClick(scrollTo(uiItem(QStringLiteral("backgroundRecenterButton"))))
                                                   && bgOf(videoItem).value(QStringLiteral("zoom")).toDouble() == 1.0);
        check(QStringLiteral("champ « Début (s) »"), uiClick(scrollTo(uiItem(QStringLiteral("mediaStartField")))));
        for (int i = 0; i < 4; ++i) {
            QKeyEvent back(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &back);
        }
        uiType(QStringLiteral("1,5"));
        enter();
        check(QStringLiteral("le point d'entrée est enregistré"), bgOf(videoItem).value(QStringLiteral("startMs")).toInt() == 1500);
        capture(window, QStringLiteral("i31-inspecteur-media.png"), &scratch);
        const QStringList mediaOverflow = widerThanTheirColumn(uiItem(QStringLiteral("inspectorPanel")));
        details.insert(QStringLiteral("inspectorOverflow"), mediaOverflow.join(QStringLiteral(" | ")));
        check(QStringLiteral("l'inspecteur d'un média tient dans sa largeur"), mediaOverflow.isEmpty());
        // Au programme : le média part de son point d'entrée ; timeline, reprise et boucle répondent.
        check(QStringLiteral("l'élément vidéo est envoyé au programme"), uiClick(uiItem(QStringLiteral("sendLiveButton"))) && live->liveItem() == videoItem);
        const bool startedAtEntry = waitFor([&] { return m_ctx.media->isLoaded() && m_ctx.media->position() >= 1400; }, 8000);
        details.insert(QStringLiteral("positionAfterLoad"), int(m_ctx.media->position()));
        check(QStringLiteral("le média part de son point d'entrée"), startedAtEntry);
        waitFor([&] { return m_ctx.media->isPlaying(); }, 4000);
        check(QStringLiteral("« Pause »"), uiClick(uiItem(QStringLiteral("playButton"))) && (settle(250), m_ctx.media->stateName() == QLatin1String("paused")));
        check(QStringLiteral("« Reprendre » s'affiche, puis relance"), uiItem(QStringLiteral("playButton"))->property("text").toString() == QStringLiteral("Reprendre")
                                                                            && uiClick(uiItem(QStringLiteral("playButton"))) && (settle(250), m_ctx.media->isPlaying()));
        check(QStringLiteral("« Boucle »"), uiClick(uiItem(QStringLiteral("loopButton"))) && m_ctx.media->isLooping()
                                                && uiClick(uiItem(QStringLiteral("loopButton"))) && !m_ctx.media->isLooping());
        const QQuickItem *timeline = uiItem(QStringLiteral("mediaTimeline"));
        check(QStringLiteral("la timeline suit la lecture"), timeline && timeline->isVisible() && timeline->isEnabled()
                                                                 && timeline->property("to").toDouble() >= 3000);
        details.insert(QStringLiteral("timeText"), uiItem(QStringLiteral("mediaTime")) ? uiItem(QStringLiteral("mediaTime"))->property("text").toString() : QString());
        check(QStringLiteral("la fin du clip prévue est affichée"), uiShowsText(QStringLiteral("fin : noir"), QStringLiteral("commandBar")));
        capture(window, QStringLiteral("i32-lecture.png"), &scratch);
        check(QStringLiteral("« Arrêt »"), uiClick(uiItem(QStringLiteral("stopButton"))));
        check(QStringLiteral("retour à l'onglet Chants (médias)"), uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel"))));
        clean(QStringLiteral("médias"), uiAudit());
    }
    end(QStringLiteral("Interface : médias — vignette, fiche, dossier, aperçu hors antenne, liste enchaînée, mise à l'échelle, point d'entrée, reprise, boucle"));

    // --- Présentation PowerPoint : rapport d'abord, puis import modifiable -----------------------------------
    begin();
    {
        const QQuickItem *button = uiItem(QStringLiteral("importPresentationButton"));
        check(QStringLiteral("« + Présentation… » dans le déroulé"), button && onScreen(button, window) && button->isEnabled());
        // Le sélecteur de fichiers du système ne se pilote pas : la boîte s'ouvre directement sur la présentation d'essai.
        QObject *dialog = window->findChild<QObject *>(QStringLiteral("presentationDialog"));
        check(QStringLiteral("boîte d'import trouvée"), dialog != nullptr);
        if (dialog)
            QMetaObject::invokeMethod(dialog, "openWith", Q_ARG(QVariant, QUrl::fromLocalFile(sample(QStringLiteral("presentations/lyne-exemple.pptx")))));
        const bool analysed = waitFor([&] {
            const QQuickItem *summary = uiItem(QStringLiteral("presentationSummary"));
            return summary && summary->isVisible() && summary->property("text").toString().contains(QStringLiteral("4 diapositive"));
        }, 10000);
        check(QStringLiteral("le rapport s'affiche : 4 diapositives"), analysed);
        settle(400);
        const QQuickItem *report = uiItem(QStringLiteral("presentationReport"));
        details.insert(QStringLiteral("reportRows"), report ? report->property("count").toInt() : 0);
        check(QStringLiteral("le rapport détaille chaque élément"), report && report->property("count").toInt() > 10);
        check(QStringLiteral("les quatre comptes : repris, convertis, à vérifier, ignorés"),
              uiItem(QStringLiteral("presentationCount-kept")) && uiItem(QStringLiteral("presentationCount-ignored"))
                  && uiItem(QStringLiteral("presentationCount-fallback")) && uiItem(QStringLiteral("presentationCount-converted")));
        check(QStringLiteral("le rapport nomme ce qui est ignoré (tableau, ellipse, animations)"),
              uiShowsText(QStringLiteral("Tableau"), QStringLiteral("presentationReport")) || uiShowsText(QStringLiteral("Animations"), QStringLiteral("presentationReport"))
                  || uiShowsText(QStringLiteral("Forme « ellipse »"), QStringLiteral("presentationReport")));
        const QQuickItem *flat = uiItem(QStringLiteral("presentationFlatButton"));
        details.insert(QStringLiteral("flatReason"), flat ? flat->property("disabledReason").toString().left(120) : QString());
        check(QStringLiteral("« Importer aplatie » dit pourquoi elle est indisponible (LibreOffice absent)"),
              flat && (flat->isEnabled() || flat->property("disabledReason").toString().contains(QStringLiteral("LibreOffice"))));
        capture(window, QStringLiteral("i33-import-pptx-rapport.png"), &scratch);
        const int before = int(service.items.size());
        check(QStringLiteral("« Importer modifiable »"), uiClick(uiItem(QStringLiteral("presentationEditableButton"))));
        const bool imported = waitFor([&] { return service.items.size() == before + 1; }, 20000);
        check(QStringLiteral("la présentation est au déroulé, 4 diapositives"),
              imported && service.items.value(live->selectedItem()).kind == QLatin1String("presentation")
                  && service.items.value(live->selectedItem()).slides.size() == 4);
        settle(600);
        check(QStringLiteral("la boîte se ferme après l'import"), dialog && !dialog->property("visible").toBool());
        check(QStringLiteral("ses diapositives s'affichent dans la zone Édition"), uiShowsText(QStringLiteral("Annonces de la semaine"), QStringLiteral("editionPanel")));
        capture(window, QStringLiteral("i34-import-pptx-diapositives.png"), &scratch);
        // L'essai rend le déroulé comme il l'a trouvé.
        m_ctx.studio->undo();
        settle(300);
        clean(QStringLiteral("présentation"), uiAudit());
    }
    end(QStringLiteral("Interface : présentation PowerPoint — rapport, import aplati expliqué, import modifiable"));

    // --- Bande défilante : réglages à la souris, affichée puis retirée -----------------------------------------------
    begin();
    {
        check(QStringLiteral("onglet Annonces"), uiClick(uiButton(QStringLiteral("Annonces"), QStringLiteral("libraryPanel"))));
        check(QStringLiteral("« Bande défilante… » ouvre les réglages"), uiClick(uiItem(QStringLiteral("tickerEditorButton")))
                                                                        && (settle(400), uiItem(QStringLiteral("tickerEditorContent"))->isVisible()));
        check(QStringLiteral("rien dans la barre tant que la bande ne passe pas"), !uiItem(QStringLiteral("tickerButton"))->isVisible());
        check(QStringLiteral("« Afficher » grisé sans message, et dit pourquoi"),
              !uiItem(QStringLiteral("tickerShowButton"))->isEnabled()
                  && !uiItem(QStringLiteral("tickerShowButton"))->property("disabledReason").toString().isEmpty());
        check(QStringLiteral("messages tapés"), uiClick(uiItem(QStringLiteral("tickerMessages"))));
        uiType(QStringLiteral("Bienvenue à toutes et à tous"));
        check(QStringLiteral("« Mettre à jour les messages »"), uiClick(uiItem(QStringLiteral("tickerApply")))
                                                               && live->tickerMap().value(QStringLiteral("messages")).toStringList()
                                                                      == QStringList { QStringLiteral("Bienvenue à toutes et à tous") });
        check(QStringLiteral("« Afficher » : la bande passe à l'antenne, « Défilant ✕ » paraît dans la barre"),
              uiClick(uiItem(QStringLiteral("tickerShowButton"))) && live->tickerMap().value(QStringLiteral("shown")).toBool()
                  && (settle(200), uiItem(QStringLiteral("tickerButton"))->isVisible()));
        check(QStringLiteral("vitesse « + »"), uiClick(uiItem(QStringLiteral("plus-tickerSpeed")))
                                              && live->tickerMap().value(QStringLiteral("speed")).toDouble() == 130.0);
        check(QStringLiteral("« En haut »"), uiClick(uiItem(QStringLiteral("tickerPosition-top")))
                                            && live->tickerMap().value(QStringLiteral("position")).toString() == QLatin1String("top"));
        settle(600);
        capture(window, QStringLiteral("i47-bande-defilante.png"), &scratch);
        clean(QStringLiteral("bande défilante"), uiAudit());
        check(QStringLiteral("« Défilant ✕ » (barre) retire la bande"), uiClick(uiItem(QStringLiteral("tickerButton")))
                                                                        && !live->tickerMap().value(QStringLiteral("shown")).toBool());
        // Un clic hors des réglages (« Défilant ✕ ») les a déjà refermés ; sinon, « Fermer ».
        if (uiItem(QStringLiteral("tickerEditorContent"))->isVisible())
            uiClick(uiItem(QStringLiteral("tickerClose")));
        settle(300);
        check(QStringLiteral("réglages refermés"), !uiItem(QStringLiteral("tickerEditorContent"))->isVisible());
        live->setTickerOption(QStringLiteral("position"), QStringLiteral("bottom"));
        live->setTickerOption(QStringLiteral("speed"), 120);
        live->setTickerMessages(QString());
    }
    end(QStringLiteral("Interface : bande défilante — réglages ouverts, « Afficher » expliqué sans message, messages tapés, affichée, "
                       "vitesse et place à la souris, « Défilant ✕ » dans la barre pendant le passage, retirée"));

    // --- Régie à deux pistes : PREVIEW et LIVE en haut, Piste 2 et Piste 1 à la souris -----------------------------
    begin();
    {
        const int song = itemIndexOfKind(QStringLiteral("song"));
        const int liveItemBefore = live->liveItem();
        const int liveSlideBefore = live->liveSlide();
        const auto disabledWithReason = [&](const char *name) {
            QQuickItem *item = uiItem(QString::fromLatin1(name));
            return item && !item->isEnabled() && !item->property("disabledReason").toString().isEmpty();
        };
        check(QStringLiteral("onglet Régie"), uiClick(uiItem(QStringLiteral("workspace-regie")))
                                              && (settle(500), uiItem(QStringLiteral("regiePanel"))->isVisible()));
        QQuickItem *monitors = uiItem(QStringLiteral("monitorsPanel"));
        QQuickItem *regie = uiItem(QStringLiteral("regiePanel"));
        check(QStringLiteral("moniteurs PREVIEW et LIVE au-dessus des pistes"),
              monitors && regie && monitors->mapToScene(QPointF(0, 0)).y() < regie->mapToScene(QPointF(0, 0)).y());
        check(QStringLiteral("le moniteur de préparation s'appelle PREVIEW"), uiShowsText(QStringLiteral("PREVIEW")));
        // U2 : PREVIEW titre la scène préparée (base + superpositions) et dit son signal, lus dans l'état d'antenne.
        details.insert(QStringLiteral("previewSummary"), m_ctx.air->previewSummary());
        details.insert(QStringLiteral("previewSignal"), m_ctx.air->previewSignal());
        check(QStringLiteral("PREVIEW : la scène préparée en titre, son signal sur l'image"),
              !m_ctx.air->previewSummary().isEmpty() && shownText(QStringLiteral("nextMonitor"), "heading") == m_ctx.air->previewSummary()
                  && shownText(QStringLiteral("nextMonitorSignal")) == m_ctx.air->previewSignal());
        check(QStringLiteral("la barre d'état dit ce qui est à l'antenne"), shownText(QStringLiteral("roomSegment")) == m_ctx.air->antennaText()
                                                                             && m_ctx.air->antennaText().startsWith(QStringLiteral("ANTENNE : ")));
        check(QStringLiteral("« Clic = direct » éteint au départ"), !uiItem(QStringLiteral("regieClickLive"))->property("active").toBool());
        // Les caméras du poste, en tête de la Piste 1. Sans l'accord de macOS : grisées avec la raison ; « Autoriser les
        // caméras » est proposé, et l'essai ne le clique jamais (c'est à la personne de répondre à macOS).
        if (m_ctx.sources && !m_ctx.sources->availableCameras().isEmpty()) {
            details.insert(QStringLiteral("cameraCount"), int(m_ctx.sources->availableCameras().size()));
            details.insert(QStringLiteral("cameraPermission"), m_ctx.sources->cameraPermission());
            check(QStringLiteral("caméras du poste en tête de la Piste 1"), uiItem(QStringLiteral("regieCamera-0")) != nullptr);
            if (m_ctx.sources->cameraPermission() != QLatin1String("granted"))
                check(QStringLiteral("caméra sans autorisation : grisée avec sa raison, « Autoriser les caméras » proposé"),
                      disabledWithReason("regieCameraPreview-0") && disabledWithReason("regieCameraLive-0") && disabledWithReason("regieCameraPip-0")
                          && uiItem(QStringLiteral("cameraPermissionButton")) != nullptr);
        }
        // Téléphones en SRT : ajouté par la fenêtre, sa carte attend (grisée, avec la raison), retiré.
        if (m_ctx.sources && m_ctx.sources->srtAvailable()) {
            const int before = int(m_ctx.sources->networkSources().size());
            check(QStringLiteral("« Ajouter un téléphone… » ouvre la fenêtre des téléphones"),
                  uiClick(uiItem(QStringLiteral("addPhoneSource"))) && (settle(400), uiItem(QStringLiteral("phonePopupContent"))->isVisible()));
            QUdpSocket probe;
            probe.bind(QHostAddress::Any, 0);
            const int port = probe.localPort();
            probe.close();
            uiItem(QStringLiteral("phonePort"))->setProperty("text", QString::number(port));
            check(QStringLiteral("« Ajouter » : le téléphone écoute, son adresse et son mot de passe s'affichent"),
                  uiClick(uiItem(QStringLiteral("phoneAdd"))) && (settle(500), int(m_ctx.sources->networkSources().size()) == before + 1)
                      && uiItem(QStringLiteral("phoneAddress-%1").arg(before)) != nullptr
                      && uiItem(QStringLiteral("phoneAddress-%1").arg(before))->property("text").toString().contains(QStringLiteral(":%1").arg(port)));
            capture(window, QStringLiteral("i52-regie-telephone.png"), &scratch);
            clean(QStringLiteral("régie : fenêtre des téléphones"), uiAudit());
            check(QStringLiteral("fenêtre des téléphones fermée"), uiClick(uiItem(QStringLiteral("phoneClose")))
                                                                     && (settle(300), !uiItem(QStringLiteral("phonePopupContent"))->isVisible()));
            const int card = int(m_ctx.sources->availableCameras().size()) - 1;
            check(QStringLiteral("la carte du téléphone attend, grisée avec sa raison"),
                  disabledWithReason(qPrintable(QStringLiteral("regieCameraPreview-%1").arg(card)))
                      && uiItem(QStringLiteral("regieCameraPreview-%1").arg(card))->property("disabledReason").toString().contains(QStringLiteral("n'envoie rien")));
            check(QStringLiteral("téléphone retiré"), uiClick(uiItem(QStringLiteral("addPhoneSource")))
                                                       && (settle(400), uiClick(uiItem(QStringLiteral("phoneRemove-%1").arg(before))))
                                                       && (settle(400), int(m_ctx.sources->networkSources().size()) == before)
                                                       && uiClick(uiItem(QStringLiteral("phoneClose"))));
        }
        // Lyne Broadcast : un QR à usage unique s'affiche, avec son compte à rebours, puis s'annule.
        if (m_ctx.broadcast) {
            m_ctx.broadcast->setPreferredPort(0);   // un port libre : une autre Lyne peut tenir le 9443 sur ce poste
            check(QStringLiteral("« Appairer par QR… » ouvre la fenêtre Lyne Broadcast"),
                  uiClick(uiItem(QStringLiteral("addLynePhone"))) && (settle(400), uiItem(QStringLiteral("lynePopupContent"))->isVisible()));
            check(QStringLiteral("« Créer le QR » : un QR à usage unique, avec son compte à rebours"),
                  uiClick(uiItem(QStringLiteral("lyneInviteCreate"))) && (settle(600), m_ctx.broadcast->isListening())
                      && !m_ctx.broadcast->invite().value(QStringLiteral("link")).toString().isEmpty()
                      && uiItem(QStringLiteral("lyneQr"))->isVisible()
                      && uiItem(QStringLiteral("lyneCountdown"))->property("text").toString().contains(QStringLiteral("une seule fois")));
            capture(window, QStringLiteral("i53-lyne-broadcast-qr.png"), &scratch);
            clean(QStringLiteral("régie : fenêtre Lyne Broadcast"), uiAudit());

            // Un téléphone simulé scanne ce QR et s'appaire (épinglage de la clé : essayé dans tst_broadcast_hub).
            const QUrlQuery invite(QUrl(m_ctx.broadcast->invite().value(QStringLiteral("link")).toString()));
            QWebSocket phone;
            QSslConfiguration tls = QSslConfiguration::defaultConfiguration();
            tls.setPeerVerifyMode(QSslSocket::VerifyNone);
            phone.setSslConfiguration(tls);
            QJsonObject paired;
            connect(&phone, &QWebSocket::textMessageReceived, this, [&paired](const QString &text) {
                const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
                if (message.value(QStringLiteral("type")).toString() == QLatin1String("paired"))
                    paired = message;
            });
            connect(&phone, &QWebSocket::connected, this, [&phone, &invite] {
                phone.sendTextMessage(QString::fromUtf8(QJsonDocument(QJsonObject {
                    { QStringLiteral("type"), QStringLiteral("pair") }, { QStringLiteral("v"), 1 },
                    { QStringLiteral("pairing_token"), invite.queryItemValue(QStringLiteral("t")) },
                    { QStringLiteral("device"), QJsonObject { { QStringLiteral("name"), QStringLiteral("Téléphone simulé") },
                                                              { QStringLiteral("model"), QStringLiteral("simulateur") } } } }).toJson(QJsonDocument::Compact)));
            });
            const QString port = invite.queryItemValue(QStringLiteral("h")).section(QLatin1Char(':'), -1);
            phone.open(QUrl(QStringLiteral("wss://127.0.0.1:%1/broadcast").arg(port)));
            const bool gateway = uiItem(QStringLiteral("lyneGatewayState"))->property("text").toString().contains(QStringLiteral("prête"));
            check(QStringLiteral("un téléphone scanne le QR : appairé, listé dans la fenêtre, le QR a servi"),
                  waitFor([&] { return !paired.isEmpty(); }, 8000) && m_ctx.broadcast->invite().isEmpty()
                      && (settle(400), uiItem(QStringLiteral("lynePhoneRemove-0")) && uiItem(QStringLiteral("lynePhoneRemove-0"))->isVisible()));
            const QString phoneSource = BroadcastHub::sourceIdOf(paired.value(QStringLiteral("phone_id")).toString());
            const auto offered = [&] {
                for (const CameraDirectory::Camera &camera : m_ctx.sources->availableCameras())
                    if (camera.id == phoneSource)
                        return true;
                return false;
            };
            if (gateway) {
                // Passerelle installée : elle démarre, le téléphone reçoit où publier, et la Piste 1 le propose comme caméra.
                check(QStringLiteral("la passerelle vidéo démarre et donne au téléphone où publier ; la Piste 1 le propose"),
                      paired.value(QStringLiteral("ingest")).toObject().value(QStringLiteral("whip_url")).toString().startsWith(QStringLiteral("https://"))
                          && uiItem(QStringLiteral("lyneGatewayState"))->property("text").toString().contains(QStringLiteral("en marche"))
                          && offered());
            } else {
                details.insert(QStringLiteral("passerelleLyneBroadcastNonEssayee"), QStringLiteral("MediaMTX absent sur ce poste (tools/fetch-mediamtx.sh)"));
            }
            capture(window, QStringLiteral("i54-lyne-broadcast-appaire.png"), &scratch);
            // Le téléphone simulé envoie une vraie image (ffmpeg du système, WHIP en https avec ses propres accès) :
            // sa carte de la Piste 1 la reçoit ; « Aperçu » la met dans PREVIEW avec son signal ; « Direct » la met à
            // l'antenne, et l'antenne le dit (au programme, pas « en attente »). Ce que l'essai réel avait montré.
            const QString ffmpeg = QStandardPaths::findExecutable(QStringLiteral("ffmpeg"), { QStringLiteral("/opt/homebrew/bin"), QStringLiteral("/usr/local/bin") });
            QProcess publisher;
            if (gateway && !ffmpeg.isEmpty() && !m_ctx.broadcast->pairedPhones().isEmpty()) {
                const BroadcastHub::Phone simulated = m_ctx.broadcast->pairedPhones().constFirst();
                const QString whip = paired.value(QStringLiteral("ingest")).toObject().value(QStringLiteral("whip_url")).toString();
                publisher.start(ffmpeg, { "-hide_banner", "-loglevel", "error", "-re", "-f", "lavfi", "-i", "testsrc2=size=1280x720:rate=30",
                                          "-c:v", "libx264", "-preset", "ultrafast", "-tune", "zerolatency", "-profile:v", "baseline", "-bf", "0",
                                          "-g", "30", "-pix_fmt", "yuv420p", "-f", "whip", "-authorization",
                                          simulated.publishUser + QLatin1Char(':') + simulated.publishPass, whip });
                const QUrl source(QStringLiteral("srtc:") + phoneSource);
                const bool received = waitFor([&] { return m_ctx.sources->deliveringOf(source) == 1; }, 20000);
                details.insert(QStringLiteral("telephoneSimuleRecu"), received);
                int card = -1;
                const QList<CameraDirectory::Camera> cameras = m_ctx.sources->availableCameras();
                for (int i = 0; i < cameras.size(); ++i)
                    if (cameras.at(i).id == phoneSource)
                        card = i;
                uiClick(uiItem(QStringLiteral("lyneClose")));
                settle(300);
                check(QStringLiteral("le téléphone envoie : sa carte « Aperçu » le met dans PREVIEW, signal actif"),
                      received && card >= 0 && uiClick(uiItem(QStringLiteral("regieCameraPreview-%1").arg(card)))
                          && waitFor([&] { return m_ctx.air->previewSignal() == QStringLiteral("SIGNAL ACTIF"); }, 4000)
                          && m_ctx.air->previewSummary().startsWith(QStringLiteral("Caméra")));
                const int liveItemBefore = live->liveItem();
                const int liveSlideBefore = live->liveSlide();
                check(QStringLiteral("« Direct » : le téléphone à l'antenne, et l'antenne le dit (pas « en attente »)"),
                      card >= 0 && uiClick(uiItem(QStringLiteral("regieCameraLive-%1").arg(card)))
                          && waitFor([&] { return m_ctx.air->program() != QLatin1String("none"); }, 3000)
                          && m_ctx.air->programSummary().startsWith(QStringLiteral("Caméra"))
                          && shownText(QStringLiteral("liveMonitor"), "zone") != QStringLiteral("EN ATTENTE"));
                details.insert(QStringLiteral("telephoneAntenne"), m_ctx.air->antennaText());
                capture(window, QStringLiteral("i57-telephone-a-l-antenne.png"), &scratch);
                // La régie revient où elle était ; le téléphone cesse d'envoyer.
                if (liveItemBefore >= 0)
                    live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
                live->clearPreview();
                publisher.kill();
                publisher.waitForFinished(3000);
                uiClick(uiItem(QStringLiteral("addLynePhone")));
                settle(400);
            } else {
                details.insert(QStringLiteral("telephoneSimuleNonEssaye"), QStringLiteral("passerelle ou ffmpeg absents"));
            }
            check(QStringLiteral("« Retirer » demande confirmation, puis le téléphone n'est plus appairé ni proposé"),
                  uiClick(uiItem(QStringLiteral("lynePhoneRemove-0"))) && (settle(200), m_ctx.broadcast->phones().size() == 1)
                      && uiItem(QStringLiteral("lynePhoneRemove-0"))->property("text").toString().contains(QStringLiteral("Confirmer"))
                      && uiClick(uiItem(QStringLiteral("lynePhoneRemove-0")))
                      && waitFor([&] { return m_ctx.broadcast->phones().isEmpty() && !offered(); }, 4000)
                      && waitFor([&] { return phone.state() == QAbstractSocket::UnconnectedState; }, 4000)
                      && (!gateway || uiItem(QStringLiteral("lyneGatewayState"))->property("text").toString().contains(QStringLiteral("prête"))));

            check(QStringLiteral("nouveau QR puis « Annuler le QR » : il ne sert plus"),
                  uiClick(uiItem(QStringLiteral("lyneInviteCreate"))) && (settle(400), !m_ctx.broadcast->invite().isEmpty())
                      && uiClick(uiItem(QStringLiteral("lyneInviteCancel"))) && (settle(300), m_ctx.broadcast->invite().isEmpty()));
            check(QStringLiteral("fenêtre Lyne Broadcast fermée"), uiClick(uiItem(QStringLiteral("lyneClose")))
                                                                   && (settle(300), !uiItem(QStringLiteral("lynePopupContent"))->isVisible()));
        }
        // U1 : dans les cartes des Pistes 1 et 2, aucun titre ni bouton coupé, à la taille courante comme en fenêtre étroite ;
        // et aucune carte ne dépasse la zone Régie sur le côté (elle y serait coupée sans que rien ne le dise).
        const auto tracksInside = [this]() {
            const QQuickItem *panel = uiItem(QStringLiteral("regiePanel"));
            if (!panel)
                return false;
            const QRectF zone = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height()));
            for (const char *name : { "regieSources", "regieTrack2", "regieTrack1Next", "bandFromSelection" }) {
                const QQuickItem *item = uiItem(QString::fromLatin1(name));
                if (!item)
                    return false;
                const QRectF own = item->mapRectToScene(QRectF(0, 0, item->width(), item->height()));
                if (own.left() < zone.left() - 1 || own.right() > zone.right() + 1)
                    return false;
            }
            return true;
        };
        {
            const QJsonObject tracks = uiAudit();
            capture(window, QStringLiteral("i56-regie-pistes.png"), &scratch);
            details.insert(QStringLiteral("pistesTextesCoupes"), tracks.value(QStringLiteral("cutInTracks")));
            check(QStringLiteral("Pistes 1 et 2 : aucun titre ni bouton coupé, aucune carte hors de la zone"),
                  tracks.value(QStringLiteral("cutInTracks")).toArray().isEmpty() && tracks.value(QStringLiteral("cutCommandLabels")).toArray().isEmpty()
                      && tracksInside());
            const QSize before = m_ctx.mainWindow->size();
            uiResize(1180, 760);
            const QJsonObject narrow = uiAudit();
            details.insert(QStringLiteral("pistesTextesCoupes1180"), narrow.value(QStringLiteral("cutInTracks")));
            details.insert(QStringLiteral("pistesColonnes1180"), uiItem(QStringLiteral("regieTrack2"))->property("columns").toInt());
            check(QStringLiteral("Pistes 1 et 2 en fenêtre de 1180 px : aucun titre ni bouton coupé, la grille passe à moins de colonnes"),
                  narrow.value(QStringLiteral("cutInTracks")).toArray().isEmpty() && narrow.value(QStringLiteral("cutCommandLabels")).toArray().isEmpty()
                      && uiItem(QStringLiteral("regieTrack2"))->property("columns").toInt() < 5 && tracksInside());
            capture(window, QStringLiteral("i55-regie-fenetre-etroite.png"), &scratch);
            uiResize(before.width(), before.height());
        }
        check(QStringLiteral("incrustation sans média : grisée, avec sa raison"),
              live->pipSourceLabel().isEmpty() ? (disabledWithReason("overlayPreview-pip") && disabledWithReason("overlayLive-pip")) : true);
        // La liste de la Piste 1 ne crée que les cartes proches de sa vue : on l'amène au chant, comme à la molette.
        if (QQuickItem *track = uiItem(QStringLiteral("regieTrack1")); track && song >= 0) {
            QMetaObject::invokeMethod(track, "positionViewAtIndex", Q_ARG(int, song), Q_ARG(int, 1));
            settle(300);
        }
        // Piste 1 : « Aperçu » prépare sans toucher l'antenne ; un clic sur une vignette choisit la diapositive préparée.
        check(QStringLiteral("Piste 1 : « Aperçu » sur le chant, l'antenne ne bouge pas"),
              song >= 0 && uiClick(uiItem(QStringLiteral("regieItemPreview-%1").arg(song)))
                  && (settle(400), live->previewScene().base.itemId == service.items.at(song).id) && live->liveItem() == liveItemBefore);
        check(QStringLiteral("ses diapositives paraissent"), waitFor([&] { return uiItem(QStringLiteral("regieSlide-1")) != nullptr; }, 2000));
        check(QStringLiteral("clic sur la 2e diapositive : préparée"), uiClick(uiItem(QStringLiteral("regieSlide-1")))
                                                                       && (settle(400), live->previewScene().base.slide == 1)
                                                                       && live->liveItem() == liveItemBefore);
        check(QStringLiteral("transition « Cut »"), uiClick(uiItem(QStringLiteral("regieTransition-cut"))) && live->takeTransition() == QLatin1String("cut"));
        // Piste 2 : la diapositive choisie en bandeau, préparée.
        check(QStringLiteral("Piste 2 : « Diapositive choisie » prépare le bandeau"),
              uiClick(uiItem(QStringLiteral("bandFromSelection"))) && (settle(400), live->previewScene().overlay(Scenes::kBandId) != nullptr)
                  && live->previewScene().overlay(Scenes::kBandId)->on && live->bandItem() < 0);
        settle(500);
        capture(window, QStringLiteral("i49-regie-preparation.png"), &scratch);
        clean(QStringLiteral("régie : préparation"), uiAudit());
        check(QStringLiteral("« Prendre » : PREVIEW passe à l'antenne en Cut, bandeau compris"),
              uiClick(uiItem(QStringLiteral("regieTake"))) && (settle(500), live->liveItem() == song && live->liveSlide() == 1)
                  && live->bandItem() == song && live->programSlide().value(QStringLiteral("transition")).toMap().value(QStringLiteral("type")).toString() == QLatin1String("cut")
                  && !live->isPreviewPrepared());
        check(QStringLiteral("bandeau : « Direct » le retire, la base reste"), uiClick(uiItem(QStringLiteral("overlayLive-bandeau")))
                                                                              && (settle(400), live->bandItem() < 0) && live->liveItem() == song);
        // Piste 2 : une image ou une vidéo choisie dans la liste, préparée, cadre réglé, prise, retirée.
        const QString pipName = live->pipChoices().value(0).toMap().value(QStringLiteral("name")).toString();
        check(QStringLiteral("incrustation : la liste des médias s'ouvre"), !pipName.isEmpty() && uiClick(uiItem(QStringLiteral("pipChooser"))));
        settle(400);
        check(QStringLiteral("un média choisi : incrustation préparée dans PREVIEW, l'antenne ne bouge pas"),
              uiClick(uiButton(pipName)) && (settle(400), live->previewSceneMap().value(QStringLiteral("pip")).toMap().value(QStringLiteral("name")).toString() == pipName)
                  && live->pipMap().isEmpty());
        check(QStringLiteral("« Cadre… » : en bas à gauche, petit"),
              uiClick(uiItem(QStringLiteral("pipFrameButton"))) && (settle(300), uiClick(uiItem(QStringLiteral("pipCorner-bl"))))
                  && (settle(200), uiClick(uiItem(QStringLiteral("pipSize-s"))))
                  && (settle(300), live->previewSceneMap().value(QStringLiteral("pip")).toMap().value(QStringLiteral("x")).toDouble() < 0.1)
                  && qAbs(live->previewSceneMap().value(QStringLiteral("pip")).toMap().value(QStringLiteral("w")).toDouble() - 0.22) < 0.01);
        uiClick(uiItem(QStringLiteral("pipFrameClose")));
        settle(200);
        check(QStringLiteral("« Prendre » : l'incrustation passe à l'antenne avec son cadre"),
              uiClick(uiItem(QStringLiteral("regieTake"))) && (settle(500), live->pipMap().value(QStringLiteral("name")).toString() == pipName)
                  && live->pipMap().value(QStringLiteral("x")).toDouble() < 0.1);
        settle(400);
        // Son de l'incrustation : « Son » sur la carte l'active (une image n'en a pas : grisé avec sa raison).
        {
            const bool video = live->pipMap().value(QStringLiteral("kind")).toString() == QLatin1String("video");
            details.insert(QStringLiteral("pipKind"), live->pipMap().value(QStringLiteral("kind")).toString());
            if (video) {
                check(QStringLiteral("incrustation vidéo : « Son » l'active, la carte le dit, « Son » le coupe"),
                      uiClick(uiItem(QStringLiteral("pipAudioToggle"))) && (settle(400), live->pipAudio())
                          && !shownText(QStringLiteral("pipAudioLine")).isEmpty()
                          && uiClick(uiItem(QStringLiteral("pipAudioToggle"))) && (settle(300), !live->pipAudio()));
            } else {
                check(QStringLiteral("incrustation d'une image : « Son » grisé avec sa raison"), disabledWithReason("pipAudioToggle")
                                                                                               && shownText(QStringLiteral("pipAudioLine")) == QStringLiteral("Image : sans son"));
            }
        }
        capture(window, QStringLiteral("i51-regie-incrustation.png"), &scratch);
        clean(QStringLiteral("régie : incrustation"), uiAudit());
        check(QStringLiteral("incrustation : « Direct » la retire"), uiClick(uiItem(QStringLiteral("overlayLive-pip")))
                                                                    && (settle(300), live->pipMap().isEmpty()));
        // « Clic = direct » : la vignette part tout de suite, PREVIEW ne bouge pas.
        check(QStringLiteral("« Clic = direct » allumé"), uiClick(uiItem(QStringLiteral("regieClickLive")))
                                                          && uiItem(QStringLiteral("regieClickLive"))->property("active").toBool());
        check(QStringLiteral("clic sur la 1re diapositive : à l'antenne, rien de préparé"),
              uiClick(uiItem(QStringLiteral("regieSlide-0"))) && (settle(500), live->liveSlide() == 0 && live->liveItem() == song)
                  && !live->isPreviewPrepared());
        check(QStringLiteral("« Vider la préparation » grisée et expliquée"), disabledWithReason("regieClearPreview"));
        // Rien de coupé, à d'autres tailles de fenêtre.
        for (const QSize wanted : { QSize(1280, 800), QSize(1920, 1080) }) {
            uiResize(wanted.width(), wanted.height());
            settle(400);
            clean(QStringLiteral("régie, fenêtre %1 x %2").arg(window->width()).arg(window->height()), uiAudit());
        }
        uiResize(1470, 880);
        settle(400);
        capture(window, QStringLiteral("i50-regie.png"), &scratch);
        // Remise en état pour la suite du parcours.
        uiClick(uiItem(QStringLiteral("regieClickLive")));
        uiClick(uiItem(QStringLiteral("regieTransition-slide")));
        live->clearPreview();
        if (liveItemBefore >= 0)
            live->goTo(liveItemBefore, qMax(0, liveSlideBefore));
        check(QStringLiteral("retour à la zone Édition, moniteurs dessous"),
              uiClick(uiItem(QStringLiteral("workspace-edition"))) && (settle(400), uiItem(QStringLiteral("editionPanel"))->isVisible())
                  && monitors->mapToScene(QPointF(0, 0)).y() > uiItem(QStringLiteral("editionPanel"))->mapToScene(QPointF(0, 0)).y()
                  && live->takeTransition() == QLatin1String("slide"));
    }
    end(QStringLiteral("Interface : régie à deux pistes — moniteurs PREVIEW et LIVE en haut, Aperçu et Direct sur les deux pistes, "
                       "bandeau de la diapositive choisie, Prendre en Cut, Clic = direct, rien de coupé à trois tailles"));

    // --- Fonds Lyne : galerie, ajout à la bibliothèque à la souris, pas de doublon -----------------------------------
    begin();
    {
        check(QStringLiteral("onglet Médias"), uiClick(uiButton(QStringLiteral("Médias"), QStringLiteral("libraryPanel"))));
        if (QQuickItem *scroller = uiItem(QStringLiteral("mediaTabScroller")))
            scroller->setProperty("contentY", 0);   // l'onglet est revenu en haut, comme à la molette
        settle(200);
        check(QStringLiteral("« Fonds Lyne… » ouvre la galerie"), uiClick(uiItem(QStringLiteral("backgroundGalleryButton")))
                                                                     && (settle(500), uiItem(QStringLiteral("backgroundGalleryContent")) && uiItem(QStringLiteral("backgroundGalleryContent"))->isVisible()));
        QQuickItem *tile = uiItem(QStringLiteral("backgroundTile-aurore"));
        check(QStringLiteral("les vignettes des fonds sont dessinées"), tile && waitFor([&] {
            QList<QQuickItem *> parts;
            collect(tile, &parts);
            for (QQuickItem *part : std::as_const(parts)) {
                if (part->inherits("QQuickImage") && part->property("status").toInt() == 1 /* Image.Ready */)
                    return true;
            }
            return false;
        }, 5000));
        settle(300);
        capture(window, QStringLiteral("i42-fonds-lyne.png"), &scratch);
        const int before = int(m_ctx.library->media().size());
        bool finished = false;
        bool importOk = false;
        const QMetaObject::Connection done = connect(m_ctx.studio->importer(), &MediaImporter::finished, this,
                                                     [&](bool ok, const QString &, const QString &) { finished = true; importOk = ok; });
        check(QStringLiteral("clic sur « Aurore »"), uiClick(tile));
        check(QStringLiteral("le fond rejoint la bibliothèque"), waitFor([&] { return finished; }, 15000) && importOk
                                                                     && int(m_ctx.library->media().size()) == before + 1);
        disconnect(done);
        QString added;
        for (const MediaAsset &asset : m_ctx.library->media()) {
            if (asset.name.contains(QStringLiteral("Aurore")))
                added = asset.name + QStringLiteral(" · ") + asset.provenance.rightsStatus;
        }
        details.insert(QStringLiteral("added"), added);
        settle(400);
        check(QStringLiteral("la vignette dit « Dans la bibliothèque »"), uiShowsText(QStringLiteral("✓ Dans la bibliothèque"), QStringLiteral("backgroundGalleryContent")));
        check(QStringLiteral("un second clic ne l'ajoute pas deux fois"), uiClick(uiItem(QStringLiteral("backgroundTile-aurore")))
                                                                          && (settle(400), int(m_ctx.library->media().size()) == before + 1)
                                                                          && uiShowsText(QStringLiteral("déjà dans la bibliothèque"), QStringLiteral("backgroundGalleryContent")));
        capture(window, QStringLiteral("i43-fonds-lyne-ajoute.png"), &scratch);
        check(QStringLiteral("galerie refermée"), uiClick(uiItem(QStringLiteral("backgroundGalleryClose")))
                                                  && (settle(300), !uiItem(QStringLiteral("backgroundGalleryContent")) || !uiItem(QStringLiteral("backgroundGalleryContent"))->isVisible()));
        clean(QStringLiteral("fonds"), uiAudit());
    }
    end(QStringLiteral("Interface : fonds Lyne — galerie dessinée, fond ajouté à la bibliothèque à la souris, marqué, sans doublon"));

    // --- Thème personnel : réglages rapides et image de fond, à la souris ------------------------------------------------
    begin();
    {
        check(QStringLiteral("onglet Thèmes"), uiClick(uiButton(QStringLiteral("Thèmes"), QStringLiteral("libraryPanel"))));
        settle(300);
        QStringList idsBefore;
        for (const QVariant &row : m_ctx.studio->themes()->rows())
            idsBefore << row.toMap().value(QStringLiteral("themeId")).toString();
        // Le premier thème de la liste (toujours visible en haut de la grille).
        const QString firstTheme = idsBefore.value(0);
        check(QStringLiteral("premier thème choisi"), uiClick(uiItem(QStringLiteral("themeTile-") + firstTheme)));
        const int themesBefore = m_ctx.studio->themes()->rowCount();
        check(QStringLiteral("« Dupliquer » crée un thème personnel"), uiClick(uiButton(QStringLiteral("Dupliquer"), QStringLiteral("libraryPanel")))
                                                                     && (settle(400), m_ctx.studio->themes()->rowCount() == themesBefore + 1)
                                                                     && uiItem(QStringLiteral("themeEditor")) && uiItem(QStringLiteral("themeEditor"))->isVisible());
        QString copy;
        for (const QVariant &row : m_ctx.studio->themes()->rows()) {
            if (!idsBefore.contains(row.toMap().value(QStringLiteral("themeId")).toString()))
                copy = row.toMap().value(QStringLiteral("themeId")).toString();
        }
        const auto themeNow = [&] { return m_ctx.studio->themeDetails(copy); };
        // Le réglage du thème défile : on amène l'élément voulu en vue, comme à la molette.
        const auto reveal = [&](const QString &objectName) {
            QQuickItem *target = uiItem(objectName);
            QQuickItem *editor = uiItem(QStringLiteral("themeEditor"));
            QQuickItem *flick = editor ? editor->property("contentItem").value<QQuickItem *>() : nullptr;
            if (target && flick) {
                QQuickItem *content = flick->property("contentItem").value<QQuickItem *>();
                const double y = target->mapToItem(content ? content : flick, QPointF(0, 0)).y();
                const double maxY = qMax(0.0, flick->property("contentHeight").toDouble() - flick->height());
                flick->setProperty("contentY", qBound(0.0, y - flick->height() / 3, maxY));
                settle(200);
            }
            return target;
        };
        const QVariantList images = m_ctx.studio->imageChoices();
        const QString imageName = images.value(0).toMap().value(QStringLiteral("name")).toString();
        details.insert(QStringLiteral("themeImage"), imageName);
        check(QStringLiteral("liste des images ouverte"), !imageName.isEmpty() && uiClick(reveal(QStringLiteral("themeImageBox"))));
        check(QStringLiteral("image choisie : posée en fond du thème"), (settle(300), uiClick(uiButton(imageName)))
                                                                       && (settle(400), !themeNow().value(QStringLiteral("backgroundImage")).toMap().isEmpty()));
        check(QStringLiteral("« Ajuster » : l'image entière, le dégradé autour"),
              uiClick(reveal(QStringLiteral("themeFit-contain")))
                  && themeNow().value(QStringLiteral("backgroundImage")).toMap().value(QStringLiteral("fit")).toString() == QLatin1String("contain")
                  && uiItem(QStringLiteral("themeFit-contain"))->property("active").toBool());
        check(QStringLiteral("opacité « − » : 95 %"), uiClick(reveal(QStringLiteral("minus-themeImageOpacity")))
                                                     && qAbs(themeNow().value(QStringLiteral("backgroundImage")).toMap().value(QStringLiteral("opacity")).toDouble() - 0.95) < 1e-6);
        const auto bodySize = [&] {
            return themeNow().value(QStringLiteral("style")).toMap().value(QStringLiteral("text")).toMap()
                .value(QStringLiteral("body")).toMap().value(QStringLiteral("size")).toInt();
        };
        const int sizeBefore = bodySize();
        check(QStringLiteral("taille du texte « + »"), uiClick(reveal(QStringLiteral("plus-themeBodySize"))) && bodySize() == sizeBefore + 2
                                                      && uiItem(QStringLiteral("themeBodySizeField"))->property("text").toString() == QString::number(sizeBefore + 2));
        check(QStringLiteral("couleur du haut du dégradé choisie dans la palette"),
              uiClick(reveal(QStringLiteral("themeFromColorButton"))) && uiClick(uiItem(QStringLiteral("themeFromColorPalette-0-11")))
                  && themeNow().value(QStringLiteral("style")).toMap().value(QStringLiteral("background")).toMap().value(QStringLiteral("from")).toString() == QLatin1String("#3d8bfd"));
        uiClick(reveal(QStringLiteral("themeFromColorButton")));   // referme la palette
        // L'aperçu du thème montre l'image : la description résolue de sa vignette porte le calque « fond ».
        bool previewShowsImage = false;
        for (const QVariant &row : m_ctx.studio->themes()->rows()) {
            if (row.toMap().value(QStringLiteral("themeId")).toString() == copy)
                previewShowsImage = row.toMap().value(QStringLiteral("preview")).toMap().value(QStringLiteral("themeLayers")).toList().size() == 1;
        }
        QQuickItem *editorPreview = uiItem(QStringLiteral("themeEditorPreview"));
        QQuickItem *previewView = editorPreview && !editorPreview->childItems().isEmpty() ? editorPreview->childItems().constFirst() : nullptr;
        const bool editorPreviewShowsImage = previewView && editorPreview->isVisible()
            && previewView->property("slide").toMap().value(QStringLiteral("themeLayers")).toList().size() == 1;
        check(QStringLiteral("l'aperçu du thème montre l'image"), previewShowsImage && editorPreviewShowsImage);
        capture(window, QStringLiteral("i45-theme-image-de-fond.png"), &scratch);

        // Cadres : ajout, couleur, opacité, ordre, au-dessus du texte, limité aux versets, retrait.
        const auto shapes = [&] { return themeNow().value(QStringLiteral("shapes")).toList(); };
        check(QStringLiteral("« + Cadre » pose un bandeau"), uiClick(reveal(QStringLiteral("themeAddShape"))) && shapes().size() == 1
                                                            && uiItem(QStringLiteral("themeShapeSettings"))->isVisible());
        const QString firstShape = shapes().value(0).toMap().value(QStringLiteral("id")).toString();
        check(QStringLiteral("cadre en ambre, choisi dans la palette"),
              uiClick(reveal(QStringLiteral("themeShapeColorButton"))) && uiClick(uiItem(QStringLiteral("themeShapeColorPalette-0-7")))
                  && shapes().value(0).toMap().value(QStringLiteral("color")).toString() == QLatin1String("#f2a31b"));
        uiClick(reveal(QStringLiteral("themeShapeColorButton")));   // referme la palette
        check(QStringLiteral("opacité du cadre « − »"), uiClick(reveal(QStringLiteral("minus-themeShapeOpacity")))
                                                       && qAbs(shapes().value(0).toMap().value(QStringLiteral("opacity")).toDouble() - 0.55) < 1e-6);
        check(QStringLiteral("hauteur du cadre « + »"), uiClick(reveal(QStringLiteral("plus-themeShape-h")))
                                                       && qAbs(shapes().value(0).toMap().value(QStringLiteral("h")).toDouble() - 0.21) < 1e-6);
        check(QStringLiteral("second cadre ajouté"), uiClick(reveal(QStringLiteral("themeAddShape"))) && shapes().size() == 2);
        check(QStringLiteral("« ▲ » monte le premier cadre au-dessus du second"),
              uiClick(reveal(QStringLiteral("themeShapeUp-1"))) && shapes().value(1).toMap().value(QStringLiteral("id")).toString() == firstShape);
        check(QStringLiteral("cadre choisi dans la liste"), uiClick(reveal(QStringLiteral("themeShape-2"))));
        check(QStringLiteral("« Au-dessus du texte »"), uiClick(reveal(QStringLiteral("themeShapeOverText")))
                                                       && shapes().value(1).toMap().value(QStringLiteral("overText")).toBool());
        check(QStringLiteral("limité aux versets"), uiClick(reveal(QStringLiteral("themeShapeLayout")))
                                                   && (settle(300), uiClick(uiButton(QStringLiteral("Seulement sur les versets"))))
                                                   && shapes().value(1).toMap().value(QStringLiteral("layout")).toString() == QLatin1String("scripture"));
        capture(window, QStringLiteral("i46-theme-cadres.png"), &scratch);
        check(QStringLiteral("« ✕ » retire un cadre"), uiClick(reveal(QStringLiteral("themeShapeRemove-1"))) && shapes().size() == 1
                                                      && shapes().value(0).toMap().value(QStringLiteral("id")).toString() == firstShape);
        check(QStringLiteral("« Aucune image » retire l'image"), uiClick(reveal(QStringLiteral("themeImageBox")))
                                                                && (settle(300), uiClick(uiButton(QStringLiteral("Aucune image"))))
                                                                && (settle(300), !themeNow().contains(QStringLiteral("backgroundImage")))
                                                                && !uiItem(QStringLiteral("themeFit-cover"))->isEnabled());
        clean(QStringLiteral("thèmes"), uiAudit());
        check(QStringLiteral("thème d'essai retiré"), m_ctx.studio->deleteTheme(copy));
    }
    end(QStringLiteral("Interface : thème personnel — dupliqué, image de fond choisie, ajustée, opacité, couleur et taille à la souris, aperçu à jour, "
                       "cadres ajoutés, réglés, empilés, posés sur le texte, limités aux versets, retirés ; image retirée"));

    // --- Ergonomie de l'éditeur : couleurs, réglages à la souris, mise en forme d'une partie du texte ----------------
    begin();
    {
        // L'inspecteur défile jusqu'au réglage voulu, comme à la molette.
        // L'inspecteur entier défile (sa zone la plus extérieure, pas un champ qui défile lui-même).
        const auto shown = [&](QQuickItem *target) {
            QQuickItem *outer = nullptr;
            for (QQuickItem *parent = target ? target->parentItem() : nullptr; parent; parent = parent->parentItem()) {
                if (parent->inherits("QQuickFlickable"))
                    outer = parent;
            }
            if (outer) {
                if (QQuickItem *content = outer->property("contentItem").value<QQuickItem *>())
                    outer->setProperty("contentY", qMax(0.0, target->mapToItem(content, QPointF(0, 0)).y() - outer->height() / 3));
            }
            settle(200);
            return target;
        };
        // Glisser d'un point à un autre d'un élément (sélection d'un mot à la souris).
        const auto dragWithin = [&](QQuickItem *item, QPointF from, QPointF to) {
            if (!item)
                return false;
            const auto send = [&](QEvent::Type type, QPointF local, Qt::MouseButton button, Qt::MouseButtons buttons) {
                const QPointF scene = item->mapToScene(local);
                QMouseEvent event(type, scene, window->mapToGlobal(scene), button, buttons, Qt::NoModifier);
                QCoreApplication::sendEvent(window, &event);
                settle(30);
            };
            send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
            for (int step = 1; step <= 6; ++step)
                send(QEvent::MouseMove, from + (to - from) * (step / 6.0), Qt::NoButton, Qt::LeftButton);
            send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
            settle(250);
            return true;
        };
        const QString sentence = QStringLiteral("Jésus est la lumière du monde");
        live->selectItem(int(m_ctx.document->service().items.size()) - 1);
        const int item = m_ctx.studio->addAnnouncement(QStringLiteral("Ergonomie"), sentence);
        check(QStringLiteral("une annonce à retoucher, hors antenne"), item >= 0 && live->liveItem() != item);
        const QVariantMap programBefore = live->programSlide();
        const int liveBefore = live->liveItem();
        live->selectSlide(item, 0);
        settle(400);
        // L'objet « corps » de l'annonce, choisi dans l'inspecteur.
        QString bodyId;
        for (const QVariant &object : m_ctx.studio->slideInfo(item, 0).value(QStringLiteral("objects")).toList()) {
            if (object.toMap().value(QStringLiteral("text")).toString() == sentence)
                bodyId = object.toMap().value(QStringLiteral("id")).toString();
        }
        uiItem(QStringLiteral("inspectorPanel"))->setProperty("selectedObjectId", bodyId);
        settle(400);
        const auto object = [&] {
            for (const QVariant &value : m_ctx.document->service().items.value(item).slides.value(0).content.value(QStringLiteral("objects")).toArray().toVariantList()) {
                if (value.toMap().value(QStringLiteral("id")).toString() == bodyId)
                    return value.toMap();
            }
            return QVariantMap();
        };
        QQuickItem *area = shown(uiItem(QStringLiteral("richTextArea")));
        check(QStringLiteral("le texte s'édite mis en forme dans l'inspecteur"), area && area->isVisible() && !bodyId.isEmpty());

        // « la lumière » sélectionné à la souris, puis mis en gras et en couleur : le reste ne change pas.
        const int from = int(sentence.indexOf(QStringLiteral("la lumière")));
        const int to = from + 10;
        QRectF start, end;
        QMetaObject::invokeMethod(area, "positionToRectangle", Q_RETURN_ARG(QRectF, start), Q_ARG(int, from));
        QMetaObject::invokeMethod(area, "positionToRectangle", Q_RETURN_ARG(QRectF, end), Q_ARG(int, to));
        shown(area);
        dragWithin(area, start.center(), end.center());
        details.insert(QStringLiteral("selection"), QStringLiteral("%1–%2 (rectangles %3,%4 → %5,%6 ; focus %7 ; curseur %8)")
            .arg(area->property("selectionStart").toInt()).arg(area->property("selectionEnd").toInt())
            .arg(start.center().x()).arg(start.center().y()).arg(end.center().x()).arg(end.center().y())
            .arg(area->hasActiveFocus()).arg(area->property("cursorPosition").toInt()));
        check(QStringLiteral("« la lumière » sélectionné à la souris"),
              area->property("selectionStart").toInt() == from && area->property("selectionEnd").toInt() == to
                  && uiShowsText(QStringLiteral("Sur la sélection")));
        if (area->property("selectionStart").toInt() != from || area->property("selectionEnd").toInt() != to)
            QMetaObject::invokeMethod(area, "select", Q_ARG(int, from), Q_ARG(int, to));   // la suite s'essaie quand même
        const auto editorState = [&] {
            QQuickItem *editor = uiItem(QStringLiteral("objectTextEditor"));
            if (!editor)
                return QString();
            return QStringLiteral("bloc %6, poids affiché %7 ; sélection %1–%2 (%3), gras « %4 », objet : %5")
                .arg(editor->property("selectionStart").toInt()).arg(editor->property("selectionEnd").toInt())
                .arg(editor->property("hasSelection").toBool()).arg(editor->property("state").toMap().value(QStringLiteral("bold")).toString())
                .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(object())).toJson(QJsonDocument::Compact)).left(300))
                .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(editor->property("block").toMap())).toJson(QJsonDocument::Compact)))
                .arg(editor->property("object").toMap().value(QStringLiteral("weight")).toString());
        };
        details.insert(QStringLiteral("beforeBold"), editorState());
        check(QStringLiteral("« G » met la sélection en gras"), uiClick(shown(uiItem(QStringLiteral("textBoldButton")))));
        details.insert(QStringLiteral("afterBold"), editorState());
        QVariantList runs = object().value(QStringLiteral("runs")).toList();
        details.insert(QStringLiteral("runsAfterBold"), QJsonArray::fromVariantList(runs));
        check(QStringLiteral("seule la sélection est grasse"), runs.size() == 3
              && runs.at(1).toMap().value(QStringLiteral("text")).toString() == QStringLiteral("la lumière")
              && runs.at(1).toMap().value(QStringLiteral("bold")).toBool()
              && !runs.at(0).toMap().contains(QStringLiteral("bold")) && !object().contains(QStringLiteral("weight")));
        check(QStringLiteral("le bouton « G » est allumé pour la sélection"), uiItem(QStringLiteral("textBoldButton"))->property("active").toBool());
        check(QStringLiteral("sélecteur de couleur ouvert"), uiClick(shown(uiItem(QStringLiteral("textColorPickerButton")))));
        check(QStringLiteral("couleur orange choisie dans la palette"), uiClick(uiItem(QStringLiteral("textColorPickerPalette-0-7"))));
        check(QStringLiteral("transparence +5 % à la souris"), uiClick(shown(uiItem(QStringLiteral("plus-textColorPickerAlpha")))));
        runs = object().value(QStringLiteral("runs")).toList();
        const QString runColor = runs.value(1).toMap().value(QStringLiteral("color")).toString();
        details.insert(QStringLiteral("runColor"), runColor);
        check(QStringLiteral("la sélection seule est orange, à 95 %"), runColor == QStringLiteral("#f2f2a31b")
              && !runs.at(0).toMap().contains(QStringLiteral("color")) && !runs.at(2).toMap().contains(QStringLiteral("color")));
        capture(window, QStringLiteral("i40-mise-en-forme-selection.png"), &scratch);
        check(QStringLiteral("sélecteur de couleur refermé"), uiClick(uiItem(QStringLiteral("textColorPickerButton"))));

        // Sans sélection : l'italique va à tout le bloc.
        QRectF tail;
        QMetaObject::invokeMethod(area, "positionToRectangle", Q_RETURN_ARG(QRectF, tail), Q_ARG(int, int(sentence.size())));
        shown(area);
        dragWithin(area, tail.center(), tail.center());
        check(QStringLiteral("plus de sélection : « Sur tout le texte »"), uiShowsText(QStringLiteral("Sur tout le texte")));
        check(QStringLiteral("« I » met tout le texte en italique"), uiClick(shown(uiItem(QStringLiteral("textItalicButton"))))
                                                                       && object().value(QStringLiteral("italic")).toBool());
        check(QStringLiteral("la mise en forme de la sélection est gardée"),
              object().value(QStringLiteral("runs")).toList().size() == 3);

        // Chaque réglage numérique à la souris, avec sa valeur et son unité.
        const int size = object().value(QStringLiteral("size")).toInt();
        check(QStringLiteral("taille « + »"), uiClick(shown(uiItem(QStringLiteral("plus-textSize"))))
                                             && object().value(QStringLiteral("size")).toInt() > 0);
        details.insert(QStringLiteral("sizeAfter"), object().value(QStringLiteral("size")).toInt());
        details.insert(QStringLiteral("sizeBefore"), size);
        const double lineHeight = live->resolvedSlide(item, 0).value(QStringLiteral("objects")).toList().value(0).toMap().value(QStringLiteral("lineHeight")).toDouble();
        check(QStringLiteral("interligne « + »"), uiClick(shown(uiItem(QStringLiteral("plus-textLineHeight"))))
                                                 && object().value(QStringLiteral("lineHeight")).toDouble() > 0.8);
        details.insert(QStringLiteral("lineHeight"), QStringLiteral("%1 → %2").arg(lineHeight).arg(object().value(QStringLiteral("lineHeight")).toDouble()));
        check(QStringLiteral("espacement « + »"), uiClick(shown(uiItem(QStringLiteral("plus-textLetterSpacing"))))
                                                 && object().value(QStringLiteral("letterSpacing")).toDouble() == 1.0);
        check(QStringLiteral("opacité « − »"), uiClick(shown(uiItem(QStringLiteral("minus-objectOpacity"))))
                                              && qAbs(object().value(QStringLiteral("opacity")).toDouble() - 0.95) < 1e-6);
        check(QStringLiteral("alignement « Justifié »"), uiClick(shown(uiItem(QStringLiteral("align-justify"))))
                                                        && object().value(QStringLiteral("align")).toString() == QLatin1String("justify"));
        check(QStringLiteral("position « + »"), uiClick(shown(uiItem(QStringLiteral("plus-geometry-x"))))
                                               && object().contains(QStringLiteral("x")));
        check(QStringLiteral("contour « + »"), uiClick(shown(uiItem(QStringLiteral("plus-outline"))))
                                              && object().value(QStringLiteral("outline")).toMap().value(QStringLiteral("width")).toDouble() == 0.5);
        // La police, choisie dans la liste des polices du poste.
        QQuickItem *fonts = shown(uiItem(QStringLiteral("fontBox")));
        const QString family = fonts ? fonts->property("model").toStringList().value(1) : QString();
        check(QStringLiteral("police choisie dans la liste"), uiClick(fonts) && (settle(300), uiClick(uiButton(family)))
                                                              && object().value(QStringLiteral("font")).toString() == family);
        details.insert(QStringLiteral("font"), family);
        // La valeur s'affiche avec son unité.
        const QStringList editorOverflow = widerThanTheirColumn(uiItem(QStringLiteral("inspectorPanel")));
        details.insert(QStringLiteral("inspectorOverflow"), editorOverflow.join(QStringLiteral(" | ")));
        check(QStringLiteral("l'inspecteur d'un texte tient dans sa largeur"), editorOverflow.isEmpty());
        check(QStringLiteral("la valeur et son unité s'affichent"), uiItem(QStringLiteral("textSizeField"))
              && uiItem(QStringLiteral("value-textSize")) && uiItem(QStringLiteral("value-textSize"))->property("text").toString() == QLatin1String("px"));

        // L'aperçu montre exactement le résultat : la diapositive résolue porte le texte mis en forme, et la vignette
        // de la zone Édition l'affiche tel quel.
        const QVariantMap resolved = live->resolvedSlide(item, 0);
        QString rich;
        for (const QVariant &value : resolved.value(QStringLiteral("objects")).toList()) {
            if (value.toMap().value(QStringLiteral("id")).toString() == bodyId)
                rich = value.toMap().value(QStringLiteral("richText")).toString();
        }
        details.insert(QStringLiteral("richText"), rich);
        check(QStringLiteral("la diapositive porte « la lumière » en gras et orange"),
              rich.contains(QStringLiteral("<font color=\"#f2f2a31b\"><b><i>la lumière</i></b></font>")));
        bool previewShowsIt = false;
        {
            QList<QQuickItem *> texts;
            collect(uiItem(QStringLiteral("editionPanel")), &texts);
            for (QQuickItem *text : std::as_const(texts)) {
                if (text->inherits("QQuickText") && text->isVisible() && text->property("text").toString() == rich)
                    previewShowsIt = text->property("textFormat").toInt() == 4 /* Text.StyledText */;
            }
        }
        check(QStringLiteral("la vignette de la zone Édition affiche ce texte mis en forme"), previewShowsIt);
        capture(window, QStringLiteral("i41-mise-en-forme-apercu.png"), &scratch);
        // Rien n'est parti à l'antenne.
        check(QStringLiteral("rien n'est envoyé en direct"), live->liveItem() == liveBefore && live->programSlide() == programBefore);

        // Annuler : la dernière retouche (la police) se défait.
        check(QStringLiteral("⌘Z défait la dernière retouche"), m_ctx.studio->undo() && !object().contains(QStringLiteral("font")));
        clean(QStringLiteral("éditeur"), uiAudit());
        check(QStringLiteral("annonce d'essai retirée"), m_ctx.studio->removeItem(item));
    }
    end(QStringLiteral("Interface : éditeur — couleur (palette, transparence), réglages à la souris avec unités, police, gras et couleur sur une partie "
                       "du texte seulement, italique sur tout le bloc, aperçu exact, rien envoyé en direct"));

    // --- Séquence de montage : pistes, clips à la souris, coupe, réglages, image clé, verrou, aperçu, antenne -----
    begin();
    {
        const auto editorItems = [&](const QString &name) {
            QList<QQuickItem *> all;
            QList<QQuickItem *> found;
            collect(uiItem(QStringLiteral("sequenceEditor")), &all);
            for (QQuickItem *item : std::as_const(all)) {
                if (item->objectName() == name && item->isVisible())
                    found << item;
            }
            return found;
        };
        const auto clipOf = [&](const QString &kind, int nth = 0) -> QQuickItem * {
            int seen = 0;
            for (QQuickItem *clip : editorItems(QStringLiteral("sequenceClip"))) {
                if (clip->property("clipKind").toString() == kind && seen++ == nth)
                    return clip;
            }
            return nullptr;
        };
        const auto countOf = [&](const QString &kind) {
            int count = 0;
            for (QQuickItem *clip : editorItems(QStringLiteral("sequenceClip")))
                count += clip->property("clipKind").toString() == kind ? 1 : 0;
            return count;
        };
        // Un clip retrouvé par son identifiant : chaque retouche reconstruit les clips de la timeline, un pointeur
        // gardé d'avant ne vaut plus rien.
        const auto clipItem = [&](const QString &id) -> QQuickItem * {
            for (QQuickItem *clip : editorItems(QStringLiteral("sequenceClip"))) {
                if (clip->property("clipId").toString() == id)
                    return clip;
            }
            return nullptr;
        };
        const auto sequence = [&] { return m_ctx.studio->sequenceOf(live->selectedItem()); };
        const auto clipData = [&](const QString &id) -> QVariantMap {
            for (const QVariant &track : sequence().value(QStringLiteral("tracks")).toList()) {
                for (const QVariant &clip : track.toMap().value(QStringLiteral("clips")).toList()) {
                    if (clip.toMap().value(QStringLiteral("id")).toString() == id)
                        return clip.toMap();
                }
            }
            return {};
        };
        const auto inEditor = [&](const QString &name) { const auto list = editorItems(name); return list.isEmpty() ? nullptr : list.constFirst(); };
        const auto rowNamed = [&](const QString &list, const QString &prefix, const QString &contains) -> QQuickItem * {
            QList<QQuickItem *> all;
            collect(window->contentItem(), &all);
            for (QQuickItem *item : std::as_const(all)) {
                if (item->objectName().startsWith(prefix) && item->isVisible() && item->property("text").toString().contains(contains))
                    return item;
            }
            Q_UNUSED(list);
            return nullptr;
        };

        // Un clic à un endroit précis d'un élément (la règle de temps est plus large que l'écran).
        const auto clickAt = [&](QQuickItem *item, double x, double y) {
            if (!item)
                return false;
            const QPointF scene = item->mapToScene(QPointF(x, y));
            if (!QRectF(QPointF(0, 0), QSizeF(window->size())).contains(scene))
                return false;
            const QPointF global = window->mapToGlobal(scene);
            QMouseEvent press(QEvent::MouseButtonPress, scene, global, Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press);
            QMouseEvent release(QEvent::MouseButtonRelease, scene, global, Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release);
            settle(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 80);
            return true;
        };
        // L'inspecteur défile jusqu'au réglage voulu.
        const auto shown = [&](QQuickItem *target) {
            for (QQuickItem *parent = target ? target->parentItem() : nullptr; parent; parent = parent->parentItem()) {
                if (!parent->inherits("QQuickFlickable"))
                    continue;
                if (QQuickItem *content = parent->property("contentItem").value<QQuickItem *>())
                    parent->setProperty("contentY", qMax(0.0, target->mapToItem(content, QPointF(0, 0)).y() - parent->height() / 2));
                break;
            }
            settle(200);
            return target;
        };

        QString audioId;
        QString message;
        check(QStringLiteral("son importé dans la bibliothèque"), importMedia(sample(QStringLiteral("media/lyne-la-440.m4a")), true, &audioId, &message));
        live->selectItem(int(m_ctx.document->service().items.size()) - 1);
        settle(200);
        check(QStringLiteral("« + Séquence » ajoute une séquence au déroulé"),
              uiClick(uiItem(QStringLiteral("addSequenceButton"))) && live->selectedItemKind() == QLatin1String("sequence"));
        const int sequenceItem = live->selectedItem();
        settle(500);
        check(QStringLiteral("la timeline remplace la grille des diapositives"),
              uiItem(QStringLiteral("sequenceEditor")) && uiItem(QStringLiteral("sequenceEditor"))->isVisible()
                  && inEditor(QStringLiteral("sequenceTimeline")) && sequence().value(QStringLiteral("tracks")).toList().size() == 5);

        // Une vidéo, posée au curseur (au début).
        check(QStringLiteral("« + Média »"), uiClick(inEditor(QStringLiteral("sequenceAddMediaButton"))));
        check(QStringLiteral("la vidéo de la bibliothèque se pose sur la piste Vidéo"),
              uiClick(rowNamed({}, QStringLiteral("sequenceMedia-"), QStringLiteral("lyne-mire-h264-aac"))) && waitFor([&] { return countOf(QStringLiteral("video")) == 1; }, 2000));
        // Le curseur avance d'un clic sur la règle ; un texte s'y pose.
        QQuickItem *ruler = inEditor(QStringLiteral("sequenceRuler"));
        check(QStringLiteral("un clic sur la règle déplace le curseur (à 1 s)"),
              clickAt(ruler, 80, 12) && qAbs(m_ctx.previewSequence->position() - 1000) <= 100);
        const qint64 cursor = m_ctx.previewSequence->position();
        check(QStringLiteral("« + Texte » pose un texte au curseur"),
              uiClick(inEditor(QStringLiteral("sequenceAddTextButton"))) && waitFor([&] { return countOf(QStringLiteral("text")) == 1; }, 2000));
        const QString textId = clipOf(QStringLiteral("text")) ? clipOf(QStringLiteral("text"))->property("clipId").toString() : QString();
        details.insert(QStringLiteral("textStart"), clipData(textId).value(QStringLiteral("start")).toLongLong());
        details.insert(QStringLiteral("cursor"), cursor);
        check(QStringLiteral("le texte commence au curseur"), qAbs(clipData(textId).value(QStringLiteral("start")).toLongLong() - cursor) <= 100);
        // Son texte se tape dans le réglage du clip.
        check(QStringLiteral("l'inspecteur montre le clip choisi"), uiItem(QStringLiteral("clipInspector")) && uiItem(QStringLiteral("clipInspector"))->isVisible());
        settle(300);
        const QStringList clipOverflow = widerThanTheirColumn(uiItem(QStringLiteral("inspectorPanel")));
        details.insert(QStringLiteral("clipInspectorOverflow"), clipOverflow.join(QStringLiteral(" | ")));
        check(QStringLiteral("l'inspecteur d'un clip tient dans sa largeur"), clipOverflow.isEmpty());
        check(QStringLiteral("champ du texte du clip"), uiClick(shown(uiItem(QStringLiteral("clipText")))));
        uiType(QStringLiteral(" du matin"));
        {
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &press);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(window, &release);
        }
        settle(250);
        check(QStringLiteral("le texte du clip est enregistré"), clipData(textId).value(QStringLiteral("text")).toString().endsWith(QStringLiteral("du matin")));
        // Un son, sur la piste Son.
        check(QStringLiteral("« + Média » (son)"), uiClick(inEditor(QStringLiteral("sequenceAddMediaButton"))));
        check(QStringLiteral("le son se pose sur la piste Son"),
              uiClick(rowNamed({}, QStringLiteral("sequenceMedia-"), QStringLiteral("lyne-la-440"))) && waitFor([&] { return countOf(QStringLiteral("audio")) == 1; }, 2000));

        // Déplacer le texte à la souris (une seconde plus tard, aimantation coupée), puis raccourcir la vidéo par sa fin.
        check(QStringLiteral("« Réglages » de la séquence"), uiClick(inEditor(QStringLiteral("sequenceOptionsButton"))));
        check(QStringLiteral("aimantation coupée"), uiClick(uiItem(QStringLiteral("sequenceSnapBox"))));
        check(QStringLiteral("« Réglages » refermés"), uiClick(inEditor(QStringLiteral("sequenceOptionsButton"))));
        const qint64 before = clipData(textId).value(QStringLiteral("start")).toLongLong();
        check(QStringLiteral("le texte glissé d'une seconde"),
              uiDrag(clipOf(QStringLiteral("text")), 80, 0) && waitFor([&] { return qAbs(clipData(textId).value(QStringLiteral("start")).toLongLong() - (before + 1000)) <= 60; }, 2000));
        // La règle resserrée d'un cran : toute la vidéo tient dans la vue.
        check(QStringLiteral("dézoom de la règle"), uiClick(inEditor(QStringLiteral("sequenceZoomOut"))));
        const QString videoId = clipOf(QStringLiteral("video")) ? clipOf(QStringLiteral("video"))->property("clipId").toString() : QString();
        const qint64 videoDuration = clipData(videoId).value(QStringLiteral("duration")).toLongLong();
        QQuickItem *trimEnd = nullptr;
        {
            QList<QQuickItem *> inside;
            collect(clipOf(QStringLiteral("video")), &inside);
            for (QQuickItem *item : std::as_const(inside)) {
                if (item->objectName() == QLatin1String("trimEnd"))
                    trimEnd = item;
            }
        }
        check(QStringLiteral("la vidéo raccourcie par sa fin, à la souris"),
              uiDrag(trimEnd, -40, 0) && waitFor([&] { return clipData(videoId).value(QStringLiteral("duration")).toLongLong() < videoDuration - 300; }, 2000));
        // Couper la vidéo au curseur.
        check(QStringLiteral("la vidéo choisie d'un clic"), uiClick(clipOf(QStringLiteral("video"))));
        m_ctx.previewSequence->seek(clipData(videoId).value(QStringLiteral("duration")).toLongLong() / 2);
        settle(150);
        check(QStringLiteral("« ✂ Couper » au curseur"), uiClick(inEditor(QStringLiteral("sequenceSplitButton")))
                                                         && waitFor([&] { return countOf(QStringLiteral("video")) == 2; }, 2000));
        // Réglages à la souris : − sur l'opacité, image clé d'échelle.
        // La première moitié : celle qui commence le plus tôt.
        QQuickItem *firstHalf = clipOf(QStringLiteral("video"), 0);
        if (QQuickItem *other = clipOf(QStringLiteral("video"), 1)) {
            if (clipData(other->property("clipId").toString()).value(QStringLiteral("start")).toLongLong()
                < clipData(firstHalf->property("clipId").toString()).value(QStringLiteral("start")).toLongLong())
                firstHalf = other;
        }
        check(QStringLiteral("la première moitié choisie"), uiClick(firstHalf));
        const QString halfId = firstHalf ? firstHalf->property("clipId").toString() : QString();
        check(QStringLiteral("« − » de l'opacité"), uiClick(shown(uiItem(QStringLiteral("minus-clipOpacity"))))
                                                    && qAbs(clipData(halfId).value(QStringLiteral("opacity")).toDouble() - 0.95) < 1e-6);
        m_ctx.previewSequence->seek(200);
        settle(150);
        {
            QQuickItem *button = uiItem(QStringLiteral("keyframe-clipScale"));
            details.insert(QStringLiteral("keyframeButton"), QStringLiteral("trouvé=%1 visible=%2 actif=%3 curseur=%4 clip=%5+%6")
                .arg(button != nullptr).arg(button && button->isVisible()).arg(button && button->isEnabled())
                .arg(m_ctx.previewSequence->position()).arg(clipData(halfId).value(QStringLiteral("start")).toLongLong())
                .arg(clipData(halfId).value(QStringLiteral("duration")).toLongLong()));
        }
        const bool keyClicked = uiClick(shown(uiItem(QStringLiteral("keyframe-clipScale"))));
        details.insert(QStringLiteral("keyframeAfter"), QStringLiteral("clic=%1 état=« %2 » images=%3 curseur=%4")
            .arg(keyClicked).arg(uiItem(QStringLiteral("clipInspectorStatus")) ? uiItem(QStringLiteral("clipInspectorStatus"))->property("text").toString() : QString())
            .arg(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(clipData(halfId).value(QStringLiteral("keyframes")).toMap())).toJson(QJsonDocument::Compact)))
            .arg(m_ctx.previewSequence->position()));
        check(QStringLiteral("image clé d'échelle posée au curseur"), keyClicked
                                                                     && clipData(halfId).value(QStringLiteral("keyframes")).toMap().contains(QStringLiteral("scale")));
        // Verrou : un clip d'une piste verrouillée ne bouge pas.
        check(QStringLiteral("verrou de la piste Vidéo"), uiClick(inEditor(QStringLiteral("trackLock-4"))));
        const qint64 lockedStart = clipData(halfId).value(QStringLiteral("start")).toLongLong();
        uiDrag(clipItem(halfId), 120, 0);
        check(QStringLiteral("verrouillée, la vidéo n'a pas bougé"), clipData(halfId).value(QStringLiteral("start")).toLongLong() == lockedStart);
        check(QStringLiteral("déverrouillage"), uiClick(inEditor(QStringLiteral("trackLock-4"))));
        // Muet et solo.
        check(QStringLiteral("piste Son muette"), uiClick(inEditor(QStringLiteral("trackMute-0")))
                                                   && sequence().value(QStringLiteral("tracks")).toList().constLast().toMap().value(QStringLiteral("muted")).toBool());
        check(QStringLiteral("piste Son rendue"), uiClick(inEditor(QStringLiteral("trackMute-0"))));
        check(QStringLiteral("piste Textes en solo"), uiClick(inEditor(QStringLiteral("trackSolo-2")))
                                                       && sequence().value(QStringLiteral("tracks")).toList().at(2).toMap().value(QStringLiteral("solo")).toBool());
        check(QStringLiteral("solo retiré"), uiClick(inEditor(QStringLiteral("trackSolo-2"))));

        // L'aperçu se lit sans rien envoyer à l'antenne.
        const bool onAirBefore = live->isOnAir();
        const int liveBefore = live->liveItem();
        m_ctx.previewSequence->seek(0);
        check(QStringLiteral("« ▶ Lire » l'aperçu"), uiClick(inEditor(QStringLiteral("sequencePlayButton"))) && m_ctx.previewSequence->isPlaying());
        settle(700);
        check(QStringLiteral("l'aperçu avance sans toucher l'antenne"),
              m_ctx.previewSequence->position() > 400 && live->isOnAir() == onAirBefore && live->liveItem() == liveBefore
                  && !m_ctx.programSequence->isLoaded());
        capture(window, QStringLiteral("i38-sequence-editeur.png"), &scratch);
        check(QStringLiteral("« ⏸ Pause »"), uiClick(inEditor(QStringLiteral("sequencePlayButton"))) && !m_ctx.previewSequence->isPlaying());

        // Envoyée en direct : la séquence part du début au programme, et la barre de commande la pilote.
        check(QStringLiteral("séquence envoyée en direct"), live->sendSelectionLive() && live->liveItem() == sequenceItem
                                                                && m_ctx.programSequence->isLoaded() && m_ctx.programSequence->isPlaying());
        settle(300);
        check(QStringLiteral("la barre de commande dit « Séquence au programme » et la met en pause"),
              uiShowsText(QStringLiteral("Séquence au programme")) && uiClick(uiItem(QStringLiteral("playButton"))) && !m_ctx.programSequence->isPlaying());
        capture(window, QStringLiteral("i39-sequence-au-programme.png"), &scratch);
        // Annuler défait la dernière retouche (le solo retiré remet le solo).
        check(QStringLiteral("⌘Z défait la dernière retouche"), m_ctx.studio->undo()
                                                                && sequence().value(QStringLiteral("tracks")).toList().at(2).toMap().value(QStringLiteral("solo")).toBool());
        m_ctx.studio->redo();
        clean(QStringLiteral("séquence"), uiAudit());
        // L'essai rend le déroulé comme il l'a trouvé.
        live->clearAll();
        live->setTextCleared(false);
        live->setMediaCleared(false);
        check(QStringLiteral("séquence d'essai retirée"), m_ctx.studio->removeItem(sequenceItem));
    }
    end(QStringLiteral("Interface : séquence de montage — pistes, clips glissés et raccourcis à la souris, coupe, réglages, image clé, verrou, muet, solo, aperçu sans antenne, envoi en direct"));

    // --- Calques et raccourcis du direct --------------------------------------------------------------------
    begin();
    {
        const auto indexOf = [&](const std::function<bool(const ServiceItem &)> &wanted) {
            const auto &items = m_ctx.document->service().items;
            for (int i = 0; i < items.size(); ++i) {
                if (wanted(items.at(i)))
                    return i;
            }
            return -1;
        };
        // Deux annonces au bout du déroulé (retirées à la fin de l'essai), un chant au programme.
        live->selectItem(int(m_ctx.document->service().items.size()) - 1);
        const int firstAnnouncement = m_ctx.studio->addAnnouncement(QStringLiteral("Repas partagé"), QStringLiteral("Dimanche à midi, grande salle"));
        const int secondAnnouncement = m_ctx.studio->addAnnouncement(QStringLiteral("Chorale"), QStringLiteral("Répétition jeudi à 19 h"));
        const int song = indexOf([](const ServiceItem &item) { return item.kind == QLatin1String("song"); });
        check(QStringLiteral("un chant au programme"), song >= 0 && live->goTo(song, 0));
        settle(300);
        check(QStringLiteral("« Annonces › Lancer » fait passer les annonces par-dessus le programme, sans le changer"),
              uiClick(uiItem(QStringLiteral("announcementsButton"))) && live->isAnnouncementsOn() && live->liveItem() == song && live->liveSlide() == 0);
        settle(300);
        check(QStringLiteral("le moniteur du programme dit « ANNONCES »"), uiShowsText(QStringLiteral("ANNONCES"), QStringLiteral("previewMonitors")));
        capture(window, QStringLiteral("i36-annonces.png"), &scratch);
        check(QStringLiteral("« Annonce suivante »"), uiClick(uiItem(QStringLiteral("announcementsButton")))
                                                      && live->announcementLabel().endsWith(QStringLiteral("2/2")));
        check(QStringLiteral("« Effacer › Annonces » rend le programme tel qu'il était"),
              uiClick(uiItem(QStringLiteral("clearAnnouncementsButton"))) && !live->isAnnouncementsOn() && live->liveItem() == song);
        check(QStringLiteral("sans annonce à l'antenne, « Effacer › Annonces » est grisé avec sa raison"),
              uiItem(QStringLiteral("clearAnnouncementsButton")) && !uiItem(QStringLiteral("clearAnnouncementsButton"))->isEnabled());

        // Chaque raccourci du direct, tapé au clavier (par le chemin des vraies touches, raccourcis compris),
        // agit comme son bouton.
        const auto press = [&](const QString &action) {
            const QKeySequence sequence = QKeySequence::fromString(m_ctx.shortcuts->sequence(action), QKeySequence::PortableText);
            if (sequence.isEmpty())
                return false;
            const QKeyCombination combination = sequence[0];
            const int key = int(combination.key());
            const Qt::KeyboardModifiers modifiers = combination.keyboardModifiers();
            // Comme le fait macOS pour une vraie touche : d'abord la table des raccourcis, puis la fenêtre.
            if (!QWindowSystemInterface::handleShortcutEvent(window, 0, key, modifiers, 0, 0, 0)) {
                QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(window, QEvent::KeyPress, key, modifiers);
                QWindowSystemInterface::handleKeyEvent<QWindowSystemInterface::SynchronousDelivery>(window, QEvent::KeyRelease, key, modifiers);
            }
            settle(250);
            return true;
        };
        // Comme un opérateur : il cherche un chant (le champ prend le clavier), puis clique ailleurs dans la
        // régie. Le clavier revient à la régie : sans cela, → déplacerait le curseur du champ.
        uiClick(uiButton(QStringLiteral("Chants"), QStringLiteral("libraryPanel")));
        const bool typing = uiClick(uiItem(QStringLiteral("songSearch")))
            && KeyboardHome::isTextInput(window->activeFocusItem());
        const bool givenBack = uiClick(uiItem(QStringLiteral("liveMonitor")))
            && window->activeFocusItem() && window->activeFocusItem()->objectName() == QLatin1String("keyboardHome");
        details.insert(QStringLiteral("keyboardAfterClickOutsideField"),
                       window->activeFocusItem() ? QString::fromLatin1(window->activeFocusItem()->metaObject()->className())
                                                       + QLatin1Char(' ') + window->activeFocusItem()->objectName() : QString());
        check(QStringLiteral("un clic hors du champ de recherche rend le clavier à la régie"), typing && givenBack);
        QStringList working;
        QStringList failing;
        const auto shortcut = [&](const QString &action, const std::function<bool()> &effect) {
            const bool works = press(action) && effect();
            (works ? working : failing) << action + QStringLiteral(" (") + m_ctx.shortcuts->sequence(action) + QLatin1Char(')');
        };
        QJsonArray trace;
        const auto where = [&](const QString &action) {
            trace.append(QStringLiteral("%1 → élément %2, diapositive %3").arg(action).arg(live->liveItem()).arg(live->liveSlide()));
        };
        where(QStringLiteral("départ"));
        shortcut(QStringLiteral("next"), [&] { where(QStringLiteral("next")); return live->liveItem() == song && live->liveSlide() == 1; });
        shortcut(QStringLiteral("nextAlt"), [&] { where(QStringLiteral("nextAlt")); return live->liveItem() == song && live->liveSlide() == 2; });
        shortcut(QStringLiteral("previous"), [&] { where(QStringLiteral("previous")); return live->liveItem() == song && live->liveSlide() == 1; });
        shortcut(QStringLiteral("previousAlt"), [&] { where(QStringLiteral("previousAlt")); return live->liveItem() == song && live->liveSlide() == 0; });
        details.insert(QStringLiteral("navigation"), trace);
        shortcut(QStringLiteral("black"), [&] { return live->isBlack(); });
        shortcut(QStringLiteral("black"), [&] { return !live->isBlack(); });
        shortcut(QStringLiteral("safety"), [&] { return live->isSafety(); });
        shortcut(QStringLiteral("safety"), [&] { return !live->isSafety(); });
        shortcut(QStringLiteral("clearText"), [&] { return live->isTextCleared(); });
        shortcut(QStringLiteral("clearText"), [&] { return !live->isTextCleared(); });
        shortcut(QStringLiteral("clearMedia"), [&] { return live->isMediaCleared(); });
        shortcut(QStringLiteral("clearMedia"), [&] { return !live->isMediaCleared(); });
        shortcut(QStringLiteral("announcements"), [&] { return live->isAnnouncementsOn(); });
        shortcut(QStringLiteral("clearAnnouncements"), [&] { return !live->isAnnouncementsOn(); });
        shortcut(QStringLiteral("rehearsal"), [&] { return live->isRehearsal(); });
        shortcut(QStringLiteral("rehearsal"), [&] { return !live->isRehearsal(); });
        const int other = indexOf([](const ServiceItem &item) { return item.kind == QLatin1String("bible"); });
        live->selectItem(other);
        shortcut(QStringLiteral("sendLive"), [&] { return other >= 0 && live->liveItem() == other; });
        shortcut(QStringLiteral("clearAll"), [&] { return live->isTextCleared() && live->isMediaCleared(); });
        live->setTextCleared(false);
        live->setMediaCleared(false);
        const int video = indexOf([](const ServiceItem &item) {
            return item.kind == QLatin1String("media") && item.payload.value(QStringLiteral("mediaKind")).toString() == QLatin1String("video");
        });
        if (video >= 0 && live->goToItem(video) && waitFor([&] { return m_ctx.media->isPlaying(); }, 4000)) {
            shortcut(QStringLiteral("playPause"), [&] { return waitFor([&] { return !m_ctx.media->isPlaying(); }, 2000); });
            shortcut(QStringLiteral("playPause"), [&] { return waitFor([&] { return m_ctx.media->isPlaying(); }, 2000); });
        } else {
            failing << QStringLiteral("playPause (aucune vidéo jouée au programme)");
        }
        details.insert(QStringLiteral("shortcutsWorking"), QJsonArray::fromStringList(working));
        details.insert(QStringLiteral("shortcutsFailing"), QJsonArray::fromStringList(failing));
        // Toutes les actions de la liste des raccourcis ont été essayées.
        QStringList untried;
        for (const QVariant &action : m_ctx.shortcuts->actions()) {
            const QString key = action.toMap().value(QStringLiteral("key")).toString();
            if (!(working + failing).join(QLatin1Char(' ')).contains(key + QStringLiteral(" (")))
                untried << key;
        }
        details.insert(QStringLiteral("shortcutsUntried"), QJsonArray::fromStringList(untried));
        check(QStringLiteral("chaque raccourci du direct agit"), failing.isEmpty() && untried.isEmpty());

        // L'essai rend le déroulé comme il l'a trouvé.
        live->clearAll();
        live->setTextCleared(false);
        live->setMediaCleared(false);
        check(QStringLiteral("annonces d'essai retirées"),
              m_ctx.studio->removeItem(secondAnnouncement) && m_ctx.studio->removeItem(firstAnnouncement));
        clean(QStringLiteral("calques et raccourcis"), uiAudit());
    }
    end(QStringLiteral("Interface : annonces par-dessus le programme, effacées sans le changer ; chaque raccourci du direct agit"));

    // --- 8. Fenêtre étroite et zones repliables ---------------------------------------------------------------
    begin();
    {
        const auto collapseButtonOf = [&](const QString &panel) {
            QList<QQuickItem *> items;
            collect(uiItem(panel), &items);
            QQuickItem *found = nullptr;
            for (QQuickItem *item : std::as_const(items)) {
                if (item->objectName() == QLatin1String("collapseButton") && item->isVisible())
                    found = item;
            }
            return found;
        };
        uiResize(1180, 720);
        const QQuickItem *inspector = uiItem(QStringLiteral("inspectorPanel"));
        // Faute de place, l'inspecteur se replie de lui-même : il reste à portée par son rail.
        check(QStringLiteral("fenêtre étroite : inspecteur replié de lui-même, rail visible"),
              inspector && !inspector->isVisible() && uiItem(QStringLiteral("inspectorRail")) && uiItem(QStringLiteral("inspectorRail"))->isVisible());
        clean(QStringLiteral("fenêtre 1180 x 720"), uiAudit());
        capture(window, QStringLiteral("i05-fenetre-etroite-1180.png"), &scratch);
        check(QStringLiteral("clic sur le rail : l'inspecteur revient"), uiClick(uiItem(QStringLiteral("inspectorRail"))) && inspector && inspector->isVisible());
        clean(QStringLiteral("fenêtre 1180 x 720 avec l'inspecteur"), uiAudit());
        capture(window, QStringLiteral("i06-fenetre-etroite-inspecteur.png"), &scratch);
        // Repli voulu par l'opérateur : il tient quand la fenêtre s'agrandit.
        check(QStringLiteral("repli de l'inspecteur par son bouton"), uiClick(collapseButtonOf(QStringLiteral("inspectorPanel"))) && inspector && !inspector->isVisible());
        uiResize(1470, 880);
        check(QStringLiteral("le repli voulu tient dans une fenêtre large"), inspector && !inspector->isVisible());
        check(QStringLiteral("retour de l'inspecteur"), uiClick(uiItem(QStringLiteral("inspectorRail"))) && inspector && inspector->isVisible());
        const QQuickItem *library = uiItem(QStringLiteral("libraryPanel"));
        check(QStringLiteral("repli de la bibliothèque"), uiClick(collapseButtonOf(QStringLiteral("libraryPanel"))) && library && !library->isVisible());
        capture(window, QStringLiteral("i07-bibliotheque-repliee.png"), &scratch);
        check(QStringLiteral("retour de la bibliothèque"), uiClick(uiItem(QStringLiteral("libraryRail"))) && library && library->isVisible());
        clean(QStringLiteral("fenêtre 1470 x 880"), uiAudit());
        capture(window, QStringLiteral("i08-fenetre-1470.png"), &scratch);
        // D'autres tailles : aucun libellé de commande coupé, aucune commande hors de sa zone, rien de coupé sans
        // texte entier au survol. La taille réellement obtenue est notée (le système peut la borner à l'écran).
        QJsonArray sizes;
        for (const QSize wanted : { QSize(1280, 800), QSize(1600, 1000), QSize(1920, 1080) }) {
            uiResize(wanted.width(), wanted.height());
            settle(300);
            const QString label = QStringLiteral("%1 x %2").arg(window->width()).arg(window->height());
            sizes.append(label);
            clean(QStringLiteral("fenêtre ") + label, uiAudit());
            capture(window, QStringLiteral("i37-fenetre-%1x%2.png").arg(window->width()).arg(window->height()), &scratch);
        }
        details.insert(QStringLiteral("windowSizes"), sizes);
        uiResize(1470, 880);
        settle(300);
    }
    end(QStringLiteral("Interface : fenêtre de 1180 x 720 à 1920 x 1080 sans libellé de commande coupé, zones repliables"));

    // --- 9. Réglages : les pastilles et les boutons ouvrent le bon dialogue --------------------------------
    begin();
    {
        const auto opensAndCloses = [&](const QString &what, QQuickItem *opener, const QString &marker) {
            const bool clicked = uiClick(opener);
            const bool opened = clicked && waitFor([&] { return uiShowsText(marker); }, 2000);
            if (opened && what == QStringLiteral("bouton Écrans"))
                capture(window, QStringLiteral("i09-dialogue-ecrans.png"), &scratch);
            if (opened)
                clean(what, uiAudit());
            const bool closed = opened && uiClick(uiButton(QStringLiteral("Fermer"))) && waitFor([&] { return !uiShowsText(marker); }, 2000);
            check(what + QStringLiteral(" : ouvre et ferme « ") + marker + QStringLiteral(" »"), opened && closed);
        };
        opensAndCloses(QStringLiteral("bouton Écrans"), uiItem(QStringLiteral("screensButton")), QStringLiteral("Configuration des écrans"));
        opensAndCloses(QStringLiteral("pastille Salle"), uiItem(QStringLiteral("roomChip")), QStringLiteral("Configuration des écrans"));
        opensAndCloses(QStringLiteral("bouton Régie AV"), uiItem(QStringLiteral("avButton")), QStringLiteral("Régie audiovisuelle"));
        opensAndCloses(QStringLiteral("pastille Streaming"), uiItem(QStringLiteral("streamChip")), QStringLiteral("Régie audiovisuelle"));
        opensAndCloses(QStringLiteral("bouton Télécommande"), uiItem(QStringLiteral("remoteButton")), QStringLiteral("Télécommandes Lyne Remote"));
        opensAndCloses(QStringLiteral("bouton Lyne Admin"), uiItem(QStringLiteral("cloudButton")), QStringLiteral("Lyne Admin — synchronisation"));
    }
    end(QStringLiteral("Interface : Écrans, Régie AV, Télécommande et Lyne Admin s'ouvrent et se ferment"));
}

} // namespace lyne
