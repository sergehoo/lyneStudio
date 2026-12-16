#include "presentation/LiveSession.h"
#include "presentation/Ticker.h"
#include "core/SceneClock.h"

#include "core/Journal.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "presentation/SequencePlayer.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonDocument>
#include <cmath>
#include <QRegularExpression>
#include <QGuiApplication>
#include <QFontMetricsF>
#include <QUrl>

#include <algorithm>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("direct");

const QString kSessionService = QStringLiteral("session.serviceId");
const QString kSessionItem = QStringLiteral("session.itemId");
const QString kSessionSlide = QStringLiteral("session.slideId");
const QString kSessionMix = QStringLiteral("session.mix");
} // namespace

LiveSession::LiveSession(ServiceDocument *document, Library *library, QObject *parent)
    : QObject(parent)
    , m_document(document)
    , m_library(library)
    , m_rundownModel({ QStringLiteral("itemId"), QStringLiteral("index"), QStringLiteral("kind"), QStringLiteral("kindLabel"),
                       QStringLiteral("title"), QStringLiteral("hidden"), QStringLiteral("slideCount"),
                       QStringLiteral("duration"), QStringLiteral("notes"), QStringLiteral("live"), QStringLiteral("next"),
                       QStringLiteral("selected"), QStringLiteral("warning") },
                     QStringLiteral("itemId"), this)
    , m_slidesModel({ QStringLiteral("slideId"), QStringLiteral("index"), QStringLiteral("label"), QStringLiteral("notes"),
                      QStringLiteral("slide"), QStringLiteral("live"), QStringLiteral("next"), QStringLiteral("selected") },
                    QStringLiteral("slideId"), this)
    , m_programResolved(SlideResolver::empty())
{
    connect(m_document, &ServiceDocument::changed, this, &LiveSession::refreshAfterDocumentChange);
    m_announcementTimer.setSingleShot(true);
    connect(&m_announcementTimer, &QTimer::timeout, this, &LiveSession::nextAnnouncement);
    connect(m_library, &Library::themesChanged, this, &LiveSession::refreshAfterDocumentChange);
    connect(m_library, &Library::mediaChanged, this, &LiveSession::refreshAfterDocumentChange);

    connect(m_document, &ServiceDocument::opened, this, [this] {
        m_pointerItemId.clear();
        m_pointerSlideId.clear();
        m_programItemId.clear();
        m_programSlideId.clear();
        m_selectedItemId.clear();
        m_selectedSlideId.clear();
        m_programResolved = SlideResolver::empty();
        m_programPending = false;
        m_programSince = 0;
        m_lastPointer = {};
        m_rehearsal = false;
        m_mix = Mix::after(m_mix, Mix::Event::ServiceOpened);
        m_prepared = {};
        m_resumeMix = ProgramMix();
        m_announcementTimer.stop();

        // Reprise : si ce service était à l'antenne lors de la dernière
        // fermeture, on retient la position pour la proposer à l'opérateur.
        m_resumeItemId.clear();
        m_resumeSlideId.clear();
        if (m_library->setting(kSessionService) == service().id) {
            const QString itemId = m_library->setting(kSessionItem);
            const QString slideId = m_library->setting(kSessionSlide);
            if (positionOf(itemId, slideId).isValid()) {
                m_resumeItemId = itemId;
                m_resumeSlideId = slideId;
                // L'état des canaux à cet instant (noir, sécurité, effacements, annonces) revient avec la reprise.
                m_resumeMix = ProgramMix::fromJson(QJsonDocument::fromJson(m_library->setting(kSessionMix).toUtf8()).object());
            }
        }
    });

    connect(m_document, &ServiceDocument::closed, this, [this] {
        m_pointerItemId.clear();
        m_pointerSlideId.clear();
        m_programItemId.clear();
        m_programSlideId.clear();
        m_selectedItemId.clear();
        m_selectedSlideId.clear();
        m_resumeItemId.clear();
        m_resumeSlideId.clear();
        m_programResolved = SlideResolver::empty();
        m_programPending = false;
        m_lastPointer = {};
        m_rehearsal = false;
        updateMedia();
        rebuildModels();
        notify();
    });
}

void LiveSession::setMediaEngine(MediaEngine *engine)
{
    m_media = engine;
    if (!m_media)
        return;
    connect(m_media, &MediaEngine::loadedChanged, this, [this] {
        if (m_autoplayPending && m_media->isLoaded()) {
            m_autoplayPending = false;
            m_media->play();
        }
    });
    connect(m_media, &MediaEngine::finished, this, &LiveSession::onMediaFinished);
    // Une nouvelle lecture après un « noir » de fin de clip rend le calque média.
    connect(m_media, &MediaEngine::stateChanged, this, [this] {
        if (m_mediaEnded && m_media->isPlaying()) {
            m_mediaEnded = false;
            notify();
        }
    });
}

void LiveSession::notify()
{
    ++m_revision;
    emit changed();
}

const Service &LiveSession::service() const
{
    return m_document->service();
}

// --- Service ----------------------------------------------------------------------

bool LiveSession::isServiceOpen() const
{
    return m_document->isOpen();
}

QString LiveSession::serviceName() const
{
    return service().name;
}

QString LiveSession::serviceStatus() const
{
    return service().status;
}

QString LiveSession::serviceStatusText() const
{
    return isServiceOpen() ? serviceStatusLabel(service().status) : QString();
}

// --- Positions ----------------------------------------------------------------------

QList<LiveSession::Position> LiveSession::sequence() const
{
    QList<Position> positions;
    const auto &items = service().items;
    for (int i = 0; i < items.size(); ++i) {
        const ServiceItem &item = items.at(i);
        if (item.hidden || item.kind == QLatin1String("section"))
            continue;
        for (int s = 0; s < item.slides.size(); ++s)
            positions.append({ i, s });
    }
    return positions;
}

LiveSession::Position LiveSession::positionOf(const QString &itemId, const QString &slideId) const
{
    if (itemId.isEmpty() || slideId.isEmpty())
        return {};
    const int item = service().indexOfItem(itemId);
    if (item < 0)
        return {};
    const auto &slides = service().items.at(item).slides;
    for (int s = 0; s < slides.size(); ++s) {
        if (slides.at(s).id == slideId)
            return { item, s };
    }
    return {};
}

LiveSession::Position LiveSession::pointer() const
{
    return positionOf(m_pointerItemId, m_pointerSlideId);
}

LiveSession::Position LiveSession::nextPosition() const
{
    const QList<Position> positions = sequence();
    if (positions.isEmpty())
        return {};
    const Position current = pointer();
    if (!current.isValid()) {
        if (!m_lastPointer.isValid())
            return positions.constFirst();
        // La diapositive pointée a été supprimée : l'élément qui la suivait
        // occupe maintenant son index (ou le suivant si seul la diapositive a disparu).
        for (const Position &candidate : positions) {
            if (candidate.item > m_lastPointer.item
                || (candidate.item == m_lastPointer.item && candidate.slide >= m_lastPointer.slide))
                return candidate;
        }
        return {};
    }

    // Première diapositive visible située après le pointeur. Le pointeur peut
    // se trouver sur un élément masqué envoyé exprès : on repart de là.
    for (const Position &candidate : positions) {
        if (candidate.item > current.item || (candidate.item == current.item && candidate.slide > current.slide))
            return candidate;
    }
    return {};
}

LiveSession::Position LiveSession::previousPosition() const
{
    const QList<Position> positions = sequence();
    Position current = pointer();
    if (!current.isValid())
        current = m_lastPointer;  // diapositive pointée supprimée : on repart de son ancien emplacement
    if (!current.isValid())
        return {};
    for (auto it = positions.crbegin(); it != positions.crend(); ++it) {
        if (it->item < current.item || (it->item == current.item && it->slide < current.slide))
            return *it;
    }
    return {};
}

int LiveSession::liveItem() const
{
    return pointer().item;
}

int LiveSession::liveSlide() const
{
    return pointer().slide;
}

bool LiveSession::hasNext() const
{
    // Une préparation de la Piste 2 seule (bandeau, défilant) se prend aussi, même en fin de déroulé.
    return upcomingPosition().isValid() || !m_prepared.isEmpty();
}

bool LiveSession::hasPrevious() const
{
    return previousPosition().isValid();
}

QString LiveSession::liveItemTitle() const
{
    const Position current = pointer();
    return current.isValid() ? service().items.at(current.item).title : QString();
}

QString LiveSession::liveSlideLabel() const
{
    const Position current = pointer();
    return current.isValid() ? service().items.at(current.item).slides.at(current.slide).label : QString();
}

QString LiveSession::nextLabel() const
{
    if (cameraPrepared())
        return cameraName(m_prepared.base->deviceId);
    const Position upcoming = upcomingPosition();
    if (!upcoming.isValid())
        return {};
    const ServiceItem &item = service().items.at(upcoming.item);
    const QString label = item.slides.at(upcoming.slide).label;
    // Un libellé vide ou identique au titre (un média, une diapositive unique) n'est pas répété.
    if (upcoming.item == pointer().item)
        return label.isEmpty() ? item.title : label;
    return label.isEmpty() || label == item.title ? item.title : tr("%1 — %2").arg(item.title, label);
}

QString LiveSession::currentNotes() const
{
    const Position current = pointer();
    if (!current.isValid())
        return {};
    const ServiceItem &item = service().items.at(current.item);
    const QString slideNotes = item.slides.at(current.slide).notes;
    return slideNotes.isEmpty() ? item.notes : slideNotes;
}

// --- Rendu ----------------------------------------------------------------------------

MediaAsset LiveSession::lookupMedia(const QString &mediaId) const
{
    return m_library->mediaAsset(mediaId);
}

QVariantList LiveSession::previewSlides(const ServiceItem &item) const
{
    QVariantList slides;
    const QJsonObject style = themeStyleFor(item);
    for (const Slide &slide : item.slides) {
        slides.append(QVariantMap {
            { QStringLiteral("label"), slide.label },
            { QStringLiteral("slide"), SlideResolver::resolve(slide, style, [this](const QString &id) { return lookupMedia(id); }) },
        });
    }
    return slides;
}

QJsonObject LiveSession::themeStyleFor(const ServiceItem &item) const
{
    QString themeId = item.themeId;
    if (themeId.isEmpty())
        themeId = service().themeId;
    if (themeId.isEmpty())
        themeId = m_library->defaultThemeId();
    Theme theme = m_library->theme(themeId);
    if (theme.id.isEmpty())
        theme = m_library->theme(m_library->defaultThemeId());  // thème supprimé : repli lisible
    return theme.style;
}

QVariantMap LiveSession::resolveAt(const Position &position) const
{
    if (!position.isValid() || position.item >= service().items.size())
        return SlideResolver::empty();
    const ServiceItem &item = service().items.at(position.item);
    if (position.slide >= item.slides.size())
        return SlideResolver::empty();
    return SlideResolver::resolve(item.slides.at(position.slide), themeStyleFor(item),
                                  [this](const QString &mediaId) { return lookupMedia(mediaId); });
}

QVariantMap LiveSession::resolvedSlide(int item, int slide) const
{
    return resolveAt({ item, slide });
}

QVariantMap LiveSession::currentSlide() const
{
    return m_rehearsal ? resolveAt(pointer()) : m_programResolved;
}

QVariantMap LiveSession::nextSlide() const
{
    const Position upcoming = upcomingPosition();
    if (cameraPrepared())
        return SlideResolver::empty();   // une caméra préparée : PREVIEW la dessine par-dessus (baseSource)
    if (!upcoming.isValid() && !m_prepared.isEmpty())
        return m_programResolved;   // préparation sans autre base : PREVIEW garde celle de l'antenne
    return resolveAt(upcoming);
}

QVariantMap LiveSession::safetySlide() const
{
    ServiceItem none;
    return SlideResolver::safety(m_library->setting(QStringLiteral("safety.title"), tr("Un instant, s'il vous plaît")),
                                 m_library->setting(QStringLiteral("safety.body"), tr("La présentation reprend dans un moment.")),
                                 themeStyleFor(none));
}

QStringList LiveSession::programWarnings() const
{
    QStringList warnings = m_programResolved.value(QStringLiteral("missingMedia")).toStringList();
    // Un fond épinglé occupe le lecteur du direct : la vidéo propre à la diapositive n'est pas lue.
    if (m_mix.background.isPinned() && !SlideResolver::playableMedia(m_programResolved).value(QStringLiteral("mediaId")).toString().isEmpty())
        warnings << tr("Fond épinglé : la vidéo ou le son de cette diapositive n'est pas lu.");
    return warnings;
}

QVariantMap LiveSession::pinnedBackground() const
{
    if (!m_mix.background.isPinned())
        return {};
    Slide holder;
    holder.id = QStringLiteral("fond-epingle");
    holder.content = { { QStringLiteral("layout"), QStringLiteral("blank") },
                       { QStringLiteral("background"), QJsonObject { { QStringLiteral("type"), QStringLiteral("media") },
                                                                     { QStringLiteral("mediaId"), m_mix.background.mediaId },
                                                                     { QStringLiteral("fit"), QStringLiteral("cover") },
                                                                     { QStringLiteral("loop"), true } } } };
    return SlideResolver::resolve(holder, {}, [this](const QString &id) { return lookupMedia(id); })
        .value(QStringLiteral("background")).toMap();
}

QString LiveSession::pinnedBackgroundName() const
{
    return m_mix.background.isPinned() ? lookupMedia(m_mix.background.mediaId).name : QString();
}

// --- Bande défilante ---------------------------------------------------------------------------

QVariantMap LiveSession::tickerMap() const
{
    QVariantMap map = m_mix.toJson().value(QStringLiteral("ticker")).toObject().toVariantMap();
    map.insert(QStringLiteral("text"), m_mix.ticker.messages.join(QLatin1Char('\n')));
    return map;
}

double LiveSession::tickerDistance(qint64 nowMs) const
{
    return std::max<qint64>(0, nowMs - m_mix.ticker.startedAtMs) * m_mix.ticker.speed / 1000.0;
}

QList<double> LiveSession::tickerWidths(const QStringList &messages) const
{
    // Même police que l'affichage (celle de l'application, demi-gras, à la taille de la bande). Sans application
    // graphique (outils, essais sans écran), la largeur est estimée : rien à dessiner de toute façon.
    if (!qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        QList<double> estimated;
        for (const QString &message : messages)
            estimated << message.size() * m_mix.ticker.size * 0.55;
        return estimated;
    }
    QFont font = QGuiApplication::font();
    font.setPixelSize(m_mix.ticker.size);
    font.setWeight(QFont::DemiBold);
    const QFontMetricsF metrics(font);
    QList<double> widths;
    for (const QString &message : messages) {
        const QString key = QString::number(m_mix.ticker.size) + QLatin1Char('|') + message;
        auto it = m_tickerWidths.constFind(key);
        if (it == m_tickerWidths.constEnd())
            it = m_tickerWidths.insert(key, metrics.horizontalAdvance(message));
        widths << it.value();
    }
    return widths;
}

QVariantList LiveSession::tickerLayout(double nowMs) const
{
    const ProgramMix::Ticker &ticker = m_mix.ticker;
    if (!ticker.shown || ticker.messages.isEmpty())
        return {};
    const double gap = ticker.size * 2.5;
    const QList<Ticker::Piece> pieces = Ticker::pieces(tickerDistance(qint64(nowMs)), 1920, gap, tickerWidths(ticker.messages),
                                                       tickerWidths(ticker.previousMessages), ticker.switchAt);
    QVariantList out;
    for (const Ticker::Piece &piece : pieces) {
        const QStringList &list = piece.epoch < 0 ? ticker.previousMessages : ticker.messages;
        out.append(QVariantMap { { QStringLiteral("seq"), piece.seq }, { QStringLiteral("text"), list.value(piece.index) },
                                 { QStringLiteral("x"), piece.x }, { QStringLiteral("width"), piece.width } });
    }
    return out;
}

bool LiveSession::setTickerShown(bool shown)
{
    if (shown == m_mix.ticker.shown)
        return true;
    if (shown && m_mix.ticker.messages.isEmpty()) {
        logWarning(kCategory, tr("Bande défilante : aucun message à faire défiler."));
        return false;
    }
    m_mix.ticker.shown = shown;
    if (shown) {
        m_mix.ticker.startedAtMs = SceneClock::nowMs();
        m_mix.ticker.previousMessages.clear();
        m_mix.ticker.switchAt = -1;
    }
    logInfo(kCategory, shown ? tr("Bande défilante affichée : %n message(s).", "", int(m_mix.ticker.messages.size()))
                             : tr("Bande défilante retirée."));
    persistSession();
    notify();
    return true;
}

void LiveSession::setTickerMessages(const QString &text)
{
    QStringList messages;
    for (const QString &line : text.split(QLatin1Char('\n'))) {
        if (!line.trimmed().isEmpty())
            messages << line.trimmed();
    }
    if (messages == m_mix.ticker.messages)
        return;
    if (m_mix.ticker.shown && !m_mix.ticker.messages.isEmpty()) {
        // En cours : l'ancienne liste finit son passage, la nouvelle part juste derrière.
        m_mix.ticker.previousMessages = m_mix.ticker.messages;
        m_mix.ticker.switchAt = tickerDistance(SceneClock::nowMs());
    }
    m_mix.ticker.messages = messages;
    if (messages.isEmpty() && m_mix.ticker.shown) {
        m_mix.ticker.shown = false;
        logInfo(kCategory, tr("Bande défilante retirée : plus aucun message."));
    }
    persistSession();
    notify();
}

bool LiveSession::setTickerOption(const QString &key, const QVariant &value)
{
    ProgramMix::Ticker &ticker = m_mix.ticker;
    static const QRegularExpression hex(QStringLiteral("^#[0-9a-fA-F]{6}$"));
    if (key == QLatin1String("speed")) {
        const double speed = qBound(20.0, value.toDouble(), 800.0);
        if (ticker.shown) {
            // La position reste continue : le départ est recalé pour la nouvelle vitesse.
            const qint64 now = SceneClock::nowMs();
            const double distance = tickerDistance(now);
            ticker.startedAtMs = now - qint64(std::llround(distance * 1000.0 / speed));
        }
        ticker.speed = speed;
    } else if (key == QLatin1String("position")) {
        const QString position = value.toString();
        if (position != QLatin1String("bottom") && position != QLatin1String("top"))
            return false;
        ticker.position = position;
    } else if (key == QLatin1String("size")) {
        ticker.size = qBound(16, value.toInt(), 160);
    } else if (key == QLatin1String("color") || key == QLatin1String("background")) {
        if (!hex.match(value.toString()).hasMatch())
            return false;
        (key == QLatin1String("color") ? ticker.color : ticker.background) = value.toString().toLower();
    } else if (key == QLatin1String("backgroundOpacity")) {
        ticker.backgroundOpacity = qBound(0.0, value.toDouble(), 1.0);
    } else {
        return false;
    }
    persistSession();
    notify();
    return true;
}

bool LiveSession::pinBackground(const QString &mediaId)
{
    const MediaAsset asset = lookupMedia(mediaId);
    if (asset.id.isEmpty() || (asset.kind != QLatin1String("video") && asset.kind != QLatin1String("image")) || !asset.exists()) {
        logWarning(kCategory, asset.id.isEmpty() ? tr("Fond épinglé refusé : média introuvable.")
                              : (asset.exists() ? tr("Fond épinglé refusé : « %1 » n'est ni une vidéo ni une image.").arg(asset.name)
                                                : tr("Fond épinglé refusé : le fichier de « %1 » est introuvable.").arg(asset.name)));
        return false;
    }
    m_mix = Mix::pinned(m_mix, mediaId);
    logInfo(kCategory, tr("Fond épinglé : « %1 » reste en place quand les diapositives changent.").arg(asset.name));
    updateMedia();
    persistSession();
    notify();
    return true;
}

void LiveSession::unpinBackground()
{
    if (!m_mix.background.isPinned())
        return;
    m_mix = Mix::unpinned(m_mix);
    logInfo(kCategory, tr("Fond détaché : chaque diapositive retrouve son propre fond."));
    updateMedia();
    persistSession();
    notify();
}

// --- Navigation -------------------------------------------------------------------------

bool LiveSession::movePointer(const Position &position)
{
    if (!position.isValid() || position.item >= service().items.size())
        return false;
    const ServiceItem &item = service().items.at(position.item);
    if (item.kind == QLatin1String("section") || position.slide >= item.slides.size())
        return false;

    m_pointerItemId = item.id;
    m_pointerSlideId = item.slides.at(position.slide).id;
    m_lastPointer = position;
    m_selectedItemId = m_pointerItemId;
    m_selectedSlideId = m_pointerSlideId;
    m_mix = Mix::after(m_mix, Mix::Event::SlideChanged);  // changer de diapositive réaffiche le texte

    if (m_rehearsal) {
        logInfo(kCategory, tr("Répétition : %1 — %2 (rien n'est envoyé aux sorties publiques)")
                               .arg(item.title, item.slides.at(position.slide).label));
    } else {
        applyProgram(position);
    }

    rebuildModels();
    notify();
    return true;
}

void LiveSession::applyProgram(const Position &position)
{
    const ServiceItem &item = service().items.at(position.item);
    const Slide &slide = item.slides.at(position.slide);

    m_programItemId = item.id;
    m_programSlideId = slide.id;
    m_programResolved = resolveAt(position);
    // Envoi de la régie avec une transition choisie (Cut, Fondu) au lieu de celle de la diapositive.
    if (m_transitionOverride == QLatin1String("cut"))
        m_programResolved.insert(QStringLiteral("transition"), QVariantMap { { QStringLiteral("type"), QStringLiteral("cut") } });
    else if (m_transitionOverride == QLatin1String("fade"))
        m_programResolved.insert(QStringLiteral("transition"), QVariantMap { { QStringLiteral("type"), QStringLiteral("fade") },
                                                                             { QStringLiteral("durationMs"), 500 } });
    // La base préparée vient de passer à l'antenne (par la régie ou un autre geste) : PREVIEW repart sur la suivante.
    if (m_prepared.base) {
        const Position prepared = positionOfBase(*m_prepared.base);
        if (prepared.item == position.item && prepared.slide == position.slide)
            m_prepared.base.reset();
    }
    m_programPending = false;
    m_mediaEnded = false;
    m_programSince = QDateTime::currentMSecsSinceEpoch();
    m_mix = Mix::after(m_mix, Mix::Event::ProgramApplied);
    m_resumeItemId.clear();
    m_resumeSlideId.clear();

    // L'envoi est annoncé au journal par l'état d'antenne (AirStatus), qui sait seul si la salle le voit
    // (« En direct ») ou non (« Au programme »).
    const QStringList missing = programWarnings();
    for (const QString &name : missing)
        logError(kCategory, tr("Média manquant : « %1 ». La diapositive est au programme sans ce média.").arg(name));

    updateMedia();
    persistSession();

    if (service().status == QLatin1String("preparation"))
        m_document->setStatus(QStringLiteral("live"));
}

bool LiveSession::start()
{
    const QList<Position> positions = sequence();
    return !positions.isEmpty() && movePointer(positions.constFirst());
}

bool LiveSession::next()
{
    // « Suivant » passe PREVIEW à l'antenne : la préparation s'il y en a une, sinon la diapositive suivante.
    if (!m_prepared.isEmpty())
        return takePreviewToLive();
    return movePointer(nextPosition());
}

bool LiveSession::previous()
{
    return movePointer(previousPosition());
}

bool LiveSession::goTo(int item, int slide)
{
    return movePointer({ item, slide });
}

bool LiveSession::goToItem(int item)
{
    return movePointer({ item, 0 });
}

bool LiveSession::sendSelectionLive()
{
    const int item = selectedItem();
    const int slide = selectedSlide();
    return movePointer({ item, slide < 0 ? 0 : slide });
}

void LiveSession::onMediaFinished()
{
    if (m_rehearsal || !isOnAir())
        return;
    if (m_mediaEndAction == QLatin1String("next")) {
        if (hasNext()) {
            logInfo(kCategory, tr("Fin du clip : passage au suivant."));
            next();
            return;
        }
        // Rien après : le clip ne reste pas figé, on passe au noir.
        logInfo(kCategory, tr("Fin du clip, et fin du déroulé : noir."));
    } else if (m_mediaEndAction != QLatin1String("black")) {
        return;   // « garder la dernière image » : rien à faire
    }
    m_mediaEnded = true;
    logInfo(kCategory, tr("Fin du clip : calque média masqué (noir)."));
    notify();
}

bool LiveSession::applyProgramEdits()
{
    const Position program = positionOf(m_programItemId, m_programSlideId);
    if (!program.isValid() || !m_programPending)
        return false;
    m_programResolved = resolveAt(program);
    m_programPending = false;
    const ServiceItem &item = service().items.at(program.item);
    logInfo(kCategory, tr("Retouches appliquées au programme : %1 — %2").arg(item.title, item.slides.at(program.slide).label));
    updateMedia();
    rebuildModels();
    notify();
    return true;
}

bool LiveSession::isResumeAvailable() const
{
    return !isOnAir() && positionOf(m_resumeItemId, m_resumeSlideId).isValid();
}

QString LiveSession::resumeLabel() const
{
    const Position position = positionOf(m_resumeItemId, m_resumeSlideId);
    if (!position.isValid())
        return {};
    const ServiceItem &item = service().items.at(position.item);
    return tr("%1 — %2").arg(item.title, item.slides.at(position.slide).label);
}

bool LiveSession::resume()
{
    const Position position = positionOf(m_resumeItemId, m_resumeSlideId);
    if (!position.isValid())
        return false;
    const ProgramMix saved = m_resumeMix;
    if (!movePointer(position))
        return false;
    // Les canaux reprennent l'état d'avant l'arrêt : un écran noir reste noir, un texte effacé reste effacé.
    const QStringList restored = Mix::summary(saved);
    m_mix.black = saved.black;
    m_mix.safety = saved.safety;
    m_mix.content.cleared = saved.content.cleared;
    if (m_mix.background.cleared != saved.background.cleared || saved.background.isPinned()) {
        m_mix.background = saved.background;
        if (m_mix.background.isPinned() && !lookupMedia(m_mix.background.mediaId).exists())
            m_mix = Mix::unpinned(m_mix);   // le média épinglé a disparu : chaque diapositive reprend son fond
        updateMedia();
    }
    m_resumeMix = ProgramMix();
    m_mix.band = saved.band;
    m_mix.pip = saved.pip;
    if (m_mix.pip.shown && !(m_mix.pip.cameraId.isEmpty() ? pipRefusal(m_mix.pip.mediaId) : cameraRefusal(m_mix.pip.cameraId)).isEmpty())
        m_mix.pip.shown = false;   // le média ou la caméra incrustés ont disparu
    if (!saved.background.cameraId.isEmpty() && cameraRefusal(saved.background.cameraId).isEmpty()) {
        m_mix.background.cameraId = saved.background.cameraId;   // la caméra était en base : elle le redevient
        updateMedia();
    }
    if (m_mix.band.shown && bandItem() < 0)
        m_mix.band.shown = false;   // sa diapositive a disparu du déroulé
    if (saved.overlay.announcements)
        startAnnouncements();
    m_mix.ticker = saved.ticker;
    m_mix.ticker.previousMessages.clear();
    m_mix.ticker.switchAt = -1;
    m_mix.ticker.startedAtMs = SceneClock::nowMs();
    logInfo(kCategory, restored.isEmpty() ? tr("Reprise du direct à la position enregistrée.")
                                          : tr("Reprise du direct à la position enregistrée, avec : %1.").arg(restored.join(QStringLiteral(", "))));
    persistSession();
    notify();
    return true;
}

void LiveSession::dismissResume()
{
    if (m_resumeSlideId.isEmpty())
        return;
    m_resumeItemId.clear();
    m_resumeSlideId.clear();
    notify();
}

void LiveSession::persistSession()
{
    // Écrit après le rendu : l'enregistrement ne retarde pas l'affichage.
    const QString serviceId = service().id;
    const QString itemId = m_programItemId;
    const QString slideId = m_programSlideId;
    const QString mix = QString::fromUtf8(QJsonDocument(m_mix.toJson()).toJson(QJsonDocument::Compact));
    QMetaObject::invokeMethod(this, [this, serviceId, itemId, slideId, mix] {
        if (!m_library->isOpen())
            return;
        m_library->setSetting(kSessionService, serviceId);
        m_library->setSetting(kSessionItem, itemId);
        m_library->setSetting(kSessionSlide, slideId);
        m_library->setSetting(kSessionMix, mix);
    }, Qt::QueuedConnection);
}

// --- Bandeau : une diapositive du déroulé par-dessus la base -----------------------------------------------------

int LiveSession::bandItem() const
{
    if (!m_mix.band.shown)
        return -1;
    SceneBase base;
    base.kind = SceneBase::Kind::Slide;
    base.itemId = m_mix.band.itemId;
    base.slide = m_mix.band.slide;
    return positionOfBase(base).item;
}

int LiveSession::bandSlideIndex() const
{
    return bandItem() < 0 ? -1 : m_mix.band.slide;
}

QVariantMap LiveSession::bandSlide() const
{
    const int item = bandItem();
    if (item < 0)
        return {};
    const ServiceItem &source = service().items.at(item);
    return SlideResolver::resolveBand(source.slides.at(m_mix.band.slide), themeStyleFor(source),
                                      [this](const QString &mediaId) { return lookupMedia(mediaId); });
}

QString LiveSession::bandLabel() const
{
    const int item = bandItem();
    return item < 0 ? QString() : service().items.at(item).slides.at(m_mix.band.slide).label;
}

QString LiveSession::bandSourceLabel() const
{
    SceneBase source;
    source.kind = SceneBase::Kind::Slide;
    source.itemId = m_mix.band.itemId;
    source.slide = m_mix.band.slide;
    const Position position = positionOfBase(source);
    return position.isValid() ? tr("%1 — %2").arg(service().items.at(position.item).title,
                                                  service().items.at(position.item).slides.at(position.slide).label)
                              : QString();
}

bool LiveSession::showBand(int item, int slide)
{
    if (item < 0 || item >= service().items.size()) {
        logWarning(kCategory, tr("Bandeau : cet élément n'est pas dans le déroulé."));
        return false;
    }
    SceneBase base;
    base.kind = SceneBase::Kind::Slide;
    base.itemId = service().items.at(item).id;
    base.slide = slide;
    if (!positionOfBase(base).isValid()) {
        logWarning(kCategory, tr("Bandeau : une section n'a pas de diapositive, ou celle-ci n'existe pas."));
        return false;
    }
    if (m_mix.band.shown && m_mix.band.itemId == base.itemId && m_mix.band.slide == slide)
        return true;
    m_mix.band = { true, base.itemId, slide };
    logInfo(kCategory, tr("Bandeau à l'antenne : %1.").arg(bandLabel()));
    persistSession();
    notify();
    return true;
}

void LiveSession::hideBand()
{
    if (!m_mix.band.shown)
        return;
    m_mix.band.shown = false;
    logInfo(kCategory, tr("Bandeau retiré de l'antenne."));
    persistSession();
    notify();
}

// --- Incrustation (PiP) : une image ou une vidéo au-dessus du fond, sous le texte ------------------------------

QString LiveSession::pipRefusal(const QString &mediaId) const
{
    if (mediaId.isEmpty())
        return tr("Incrustation : choisissez une image ou une vidéo de la bibliothèque.");
    const MediaAsset asset = lookupMedia(mediaId);
    if (asset.id.isEmpty())
        return tr("Incrustation : ce média n'est pas dans la bibliothèque.");
    if (asset.kind != QLatin1String("image") && asset.kind != QLatin1String("video"))
        return tr("Incrustation : « %1 » n'a pas d'image (son seul).").arg(asset.name);
    if (!QFileInfo::exists(asset.path))
        return tr("Incrustation : le fichier de « %1 » est introuvable.").arg(asset.name);
    return {};
}

QVariantMap LiveSession::pipDescription(const QString &mediaId, const QJsonObject &rect) const
{
    if (!pipRefusal(mediaId).isEmpty())
        return {};
    const MediaAsset asset = lookupMedia(mediaId);
    const ProgramMix::Pip bounded = Mix::withPipRect({}, rect.value(QStringLiteral("x")).toDouble(0.64), rect.value(QStringLiteral("y")).toDouble(0.06),
                                                     rect.value(QStringLiteral("w")).toDouble(0.3), rect.value(QStringLiteral("h")).toDouble(0.3));
    return { { QStringLiteral("id"), QStringLiteral("pip-") + mediaId }, { QStringLiteral("mediaId"), mediaId },
             { QStringLiteral("kind"), asset.kind }, { QStringLiteral("name"), asset.name },
             { QStringLiteral("source"), QUrl::fromLocalFile(asset.path).toString() },
             { QStringLiteral("x"), bounded.x }, { QStringLiteral("y"), bounded.y }, { QStringLiteral("w"), bounded.w }, { QStringLiteral("h"), bounded.h } };
}

QVariantMap LiveSession::pipMap() const
{
    if (!m_mix.pip.shown)
        return {};
    if (!m_mix.pip.cameraId.isEmpty())
        return cameraDescription(m_mix.pip.cameraId, m_mix.pip.x, m_mix.pip.y, m_mix.pip.w, m_mix.pip.h, QStringLiteral("pip-camera-"));
    return pipDescription(m_mix.pip.mediaId, { { QStringLiteral("x"), m_mix.pip.x }, { QStringLiteral("y"), m_mix.pip.y },
                                               { QStringLiteral("w"), m_mix.pip.w }, { QStringLiteral("h"), m_mix.pip.h } });
}

QString LiveSession::pipSourceLabel() const
{
    if (!m_mix.pip.cameraId.isEmpty())
        return cameraName(m_mix.pip.cameraId);
    return m_mix.pip.mediaId.isEmpty() ? QString() : lookupMedia(m_mix.pip.mediaId).name;
}

bool LiveSession::showPip(const QString &mediaId)
{
    const QString refusal = pipRefusal(mediaId);
    if (!refusal.isEmpty()) {
        logWarning(kCategory, refusal);
        return false;
    }
    if (m_mix.pip.shown && m_mix.pip.mediaId == mediaId && m_mix.pip.cameraId.isEmpty())
        return true;
    m_mix.pip.shown = true;
    m_mix.pip.mediaId = mediaId;
    m_mix.pip.cameraId.clear();
    logInfo(kCategory, tr("Incrustation à l'antenne : %1.").arg(pipSourceLabel()));
    persistSession();
    notify();
    return true;
}

void LiveSession::hidePip()
{
    if (!m_mix.pip.shown)
        return;
    m_mix.pip.shown = false;
    logInfo(kCategory, tr("Incrustation retirée de l'antenne."));
    persistSession();
    notify();
}

bool LiveSession::setPipRect(double x, double y, double w, double h)
{
    const ProgramMix::Pip bounded = Mix::withPipRect(m_mix.pip, x, y, w, h);
    if (bounded.x == m_mix.pip.x && bounded.y == m_mix.pip.y && bounded.w == m_mix.pip.w && bounded.h == m_mix.pip.h)
        return true;
    m_mix.pip = bounded;
    persistSession();
    notify();
    return true;
}

void LiveSession::setPipAudio(bool on)
{
    if (m_mix.pip.audio == on)
        return;
    m_mix.pip.audio = on;
    logInfo(kCategory, on ? tr("Son de l'incrustation activé : il part avec elle quand elle est à l'antenne.")
                          : tr("Son de l'incrustation coupé."));
    persistSession();
    notify();
}

void LiveSession::setPipVolume(double volume)
{
    const double bounded = qBound(0.0, std::isfinite(volume) ? volume : 1.0, 1.0);
    if (qAbs(bounded - m_mix.pip.volume) < 0.005)
        return;
    m_mix.pip.volume = bounded;
    persistSession();
    notify();
}

QString LiveSession::pipAudioHold() const
{
    if (!m_mix.pip.audio || m_mix.pip.mediaId.isEmpty())
        return {};
    if (m_rehearsal)
        return tr("Répétition : les sorties publiques ne bougent pas, le son de l'incrustation non plus.");
    if (m_mix.pip.mediaId == m_loadedMediaId)
        return tr("Cette vidéo joue déjà en base : on n'entend que la base (un seul son).");
    return {};
}

QUrl LiveSession::pipAudibleSource() const
{
    if (!m_mix.pip.shown || !m_mix.pip.audio || m_mix.pip.mediaId.isEmpty() || !pipAudioHold().isEmpty())
        return {};
    const MediaAsset asset = lookupMedia(m_mix.pip.mediaId);
    if (asset.kind != QLatin1String("video") || !asset.exists())
        return {};
    return QUrl::fromLocalFile(asset.path);
}

QVariantList LiveSession::pipChoices() const
{
    QVariantList choices;
    for (const MediaAsset &asset : m_library->media()) {
        if ((asset.kind == QLatin1String("image") || asset.kind == QLatin1String("video")) && QFileInfo::exists(asset.path))
            choices.append(QVariantMap { { QStringLiteral("id"), asset.id }, { QStringLiteral("name"), asset.name }, { QStringLiteral("kind"), asset.kind } });
    }
    // Les caméras utilisables (présentes et autorisées).
    if (m_cameras) {
        for (const CameraDirectory::Camera &camera : m_cameras->availableCameras()) {
            if (m_cameras->cameraRefusal(camera.id).isEmpty())
                choices.append(QVariantMap { { QStringLiteral("id"), camera.id }, { QStringLiteral("name"), camera.name }, { QStringLiteral("kind"), QStringLiteral("camera") } });
        }
    }
    return choices;
}

// --- Caméras : en base (à la place de la diapositive) ou en incrustation ----------------------------------------

QString LiveSession::cameraRefusal(const QString &cameraId) const
{
    if (cameraId.isEmpty())
        return tr("Caméra : choisissez-en une.");
    if (!m_cameras)
        return tr("Caméra : ce poste n'en propose aucune.");
    return m_cameras->cameraRefusal(cameraId);
}

QString LiveSession::cameraName(const QString &cameraId) const
{
    if (m_cameras) {
        for (const CameraDirectory::Camera &camera : m_cameras->availableCameras()) {
            if (camera.id == cameraId)
                return camera.name;
        }
    }
    return tr("Caméra absente");
}

QVariantMap LiveSession::cameraDescription(const QString &cameraId, double x, double y, double w, double h, const QString &prefix) const
{
    if (!cameraRefusal(cameraId).isEmpty())
        return {};
    return { { QStringLiteral("id"), prefix + cameraId }, { QStringLiteral("cameraId"), cameraId }, { QStringLiteral("kind"), QStringLiteral("camera") },
             { QStringLiteral("name"), cameraName(cameraId) }, { QStringLiteral("source"), m_cameras ? m_cameras->sourceFor(cameraId) : CameraDirectory::sourceOf(cameraId) },
             { QStringLiteral("x"), x }, { QStringLiteral("y"), y }, { QStringLiteral("w"), w }, { QStringLiteral("h"), h } };
}

QVariantMap LiveSession::cameraBaseMap() const
{
    if (m_mix.background.cameraId.isEmpty() || m_mix.background.cleared)
        return {};
    return cameraDescription(m_mix.background.cameraId, 0, 0, 1, 1, QStringLiteral("base-camera-"));
}

bool LiveSession::showCameraBase(const QString &cameraId)
{
    const QString refusal = cameraRefusal(cameraId);
    if (!refusal.isEmpty()) {
        logWarning(kCategory, refusal);
        return false;
    }
    m_mix.background.cameraId = cameraId;
    m_mix.background.cleared = false;
    logInfo(kCategory, tr("Caméra en base à l'antenne : %1 (la diapositive est masquée, ce qui passe par-dessus reste).").arg(cameraName(cameraId)));
    updateMedia();
    persistSession();
    notify();
    return true;
}

bool LiveSession::showPipCamera(const QString &cameraId)
{
    const QString refusal = cameraRefusal(cameraId);
    if (!refusal.isEmpty()) {
        logWarning(kCategory, refusal);
        return false;
    }
    if (m_mix.pip.shown && m_mix.pip.cameraId == cameraId)
        return true;
    m_mix.pip.shown = true;
    m_mix.pip.cameraId = cameraId;
    m_mix.pip.mediaId.clear();
    logInfo(kCategory, tr("Caméra en incrustation : %1.").arg(cameraName(cameraId)));
    persistSession();
    notify();
    return true;
}

// --- Régie à deux pistes : PREVIEW et LIVE ----------------------------------------------------------------------

LiveSession::Position LiveSession::positionOfBase(const SceneBase &base) const
{
    if (base.kind != SceneBase::Kind::Slide)
        return {};
    const auto &items = service().items;
    for (int i = 0; i < items.size(); ++i) {
        if (items.at(i).id != base.itemId)
            continue;
        if (items.at(i).kind == QLatin1String("section") || base.slide < 0 || base.slide >= items.at(i).slides.size())
            return {};
        return { i, base.slide };
    }
    return {};
}

LiveSession::Position LiveSession::upcomingPosition() const
{
    if (m_prepared.base) {
        const Position prepared = positionOfBase(*m_prepared.base);
        if (prepared.isValid())
            return prepared;
    }
    return nextPosition();
}

Scene LiveSession::liveScene() const
{
    SceneBase base;
    const Position program = positionOf(m_programItemId, m_programSlideId);
    if (!m_mix.background.cameraId.isEmpty()) {
        base.kind = SceneBase::Kind::Camera;
        base.deviceId = m_mix.background.cameraId;
    } else if (program.isValid()) {
        base.kind = SceneBase::Kind::Slide;
        base.itemId = m_programItemId;
        base.slide = program.slide;
    }
    return Scenes::fromMix(m_mix, base);
}

Scene LiveSession::previewScene() const
{
    SceneChanges changes = m_prepared;
    const Position upcoming = upcomingPosition();
    if (cameraPrepared())
        return Scenes::composed(liveScene(), changes);
    changes.base.reset();
    if (upcoming.isValid()) {
        SceneBase base;
        base.kind = SceneBase::Kind::Slide;
        base.itemId = service().items.at(upcoming.item).id;
        base.slide = upcoming.slide;
        changes.base = base;
    }
    return Scenes::composed(liveScene(), changes);
}

QVariantMap LiveSession::sceneMap(const Scene &scene) const
{
    QVariantMap map = scene.toJson().toVariantMap();
    QVariantList layers;
    for (const Layer &layer : Scenes::stack(scene)) {
        layers.append(QVariantMap { { QStringLiteral("id"), layer.id }, { QStringLiteral("kind"), layer.kind },
                                    { QStringLiteral("class"), int(layer.layerClass) } });
    }
    map.insert(QStringLiteral("layers"), layers);
    const Position position = positionOfBase(scene.base);
    map.insert(QStringLiteral("label"), position.isValid() ? tr("%1 — %2").arg(service().items.at(position.item).title,
                                                                               service().items.at(position.item).slides.at(position.slide).label)
                                                           : QString());
    return map;
}

LiveSession::SceneWords LiveSession::describe(const Scene &scene) const
{
    SceneWords words;
    words.kind = QStringLiteral("none");
    switch (scene.base.kind) {
    case SceneBase::Kind::Camera:
        words.kind = QStringLiteral("camera");
        words.base = tr("Caméra « %1 »").arg(cameraName(scene.base.deviceId));
        words.cameraSource = m_cameras ? m_cameras->sourceFor(scene.base.deviceId) : CameraDirectory::sourceOf(scene.base.deviceId);
        break;
    case SceneBase::Kind::Media: {
        const MediaAsset asset = lookupMedia(scene.base.mediaId);
        const bool video = asset.kind == QLatin1String("video");
        words.kind = video ? QStringLiteral("video") : QStringLiteral("image");
        words.base = (video ? tr("Vidéo « %1 »") : tr("Image « %1 »")).arg(asset.name.isEmpty() ? tr("média absent") : asset.name);
        break;
    }
    case SceneBase::Kind::Slide: {
        const Position position = positionOfBase(scene.base);
        if (!position.isValid())
            break;
        const QString title = service().items.at(position.item).title;
        const QString slide = service().items.at(position.item).slides.at(position.slide).label;
        // « Titre — diapositive », sans répéter un libellé identique au titre.
        const QString name = slide.isEmpty() || slide == title ? title : tr("%1 — %2").arg(title, slide);
        const QString media = SlideResolver::playableMedia(resolveAt(position)).value(QStringLiteral("mediaId")).toString();
        const bool video = !media.isEmpty() && lookupMedia(media).kind == QLatin1String("video");
        words.kind = video ? QStringLiteral("video") : QStringLiteral("slide");
        words.base = (video ? tr("Vidéo « %1 »") : tr("Diapo « %1 »")).arg(name);
        break;
    }
    case SceneBase::Kind::None:
        break;
    }
    if (!words.base.isEmpty() && scene.mediaCleared) {
        // « Effacer média » : le fond de la base disparaît ; une caméra ou une vidéo en base ne montre plus rien.
        words.base += tr(" (média effacé)");
        if (words.kind != QLatin1String("slide")) {
            words.kind = QStringLiteral("cleared");
            words.cameraSource.clear();
        }
    }
    if (!words.base.isEmpty() && scene.textCleared && words.kind == QLatin1String("slide"))
        words.base += tr(" (texte effacé)");
    for (const SceneOverlay &overlay : scene.overlays) {
        if (!overlay.on)
            continue;
        if (overlay.kind == QLatin1String("band")) {
            words.overlays << tr("Bandeau");
        } else if (overlay.kind == QLatin1String("pip")) {
            const QString deviceId = overlay.params.value(QStringLiteral("source")).toObject().value(QStringLiteral("deviceId")).toString();
            const QString mediaId = overlay.params.value(QStringLiteral("mediaId")).toString();
            const QString name = !deviceId.isEmpty() ? cameraName(deviceId) : (mediaId.isEmpty() ? QString() : lookupMedia(mediaId).name);
            words.overlays << (name.isEmpty() ? tr("PiP") : tr("PiP « %1 »").arg(name));
        } else if (overlay.kind == QLatin1String("ticker")) {
            words.overlays << tr("Bande défilante");
        } else if (overlay.kind == QLatin1String("announcement")) {
            words.overlays << tr("Annonces");
        } else if (overlay.kind == QLatin1String("title")) {
            words.overlays << tr("Titre");
        } else if (overlay.kind == QLatin1String("logo")) {
            words.overlays << tr("Logo");
        }
    }
    return words;
}

QVariantMap LiveSession::liveSceneMap() const
{
    if (m_liveSceneRevision == m_revision)
        return m_liveSceneCache;
    m_liveSceneRevision = m_revision;
    QVariantMap &map = m_liveSceneCache;
    map = sceneMap(liveScene());
    map.insert(QStringLiteral("safety"), m_mix.safety);
    map.insert(QStringLiteral("black"), m_mix.black);
    return map;
}

QVariantMap LiveSession::previewSceneMap() const
{
    if (m_previewSceneRevision == m_revision)
        return m_previewSceneCache;
    m_previewSceneRevision = m_revision;
    const Scene scene = previewScene();
    QVariantMap &map = m_previewSceneCache;
    map = sceneMap(scene);
    map.insert(QStringLiteral("prepared"), !m_prepared.isEmpty());
    map.insert(QStringLiteral("slide"), resolveAt(positionOfBase(scene.base)));
    if (scene.base.kind == SceneBase::Kind::Camera && !scene.mediaCleared)
        map.insert(QStringLiteral("baseSource"), cameraDescription(scene.base.deviceId, 0, 0, 1, 1, QStringLiteral("base-camera-")));
    // Ce que le moniteur PREVIEW dessine par-dessus la base : le bandeau résolu et la bande défilante.
    const SceneOverlay *band = scene.overlay(Scenes::kBandId);
    if (band && band->on) {
        SceneBase source;
        source.kind = SceneBase::Kind::Slide;
        source.itemId = band->params.value(QStringLiteral("itemId")).toString();
        source.slide = band->params.value(QStringLiteral("slide")).toInt(0);
        const Position position = positionOfBase(source);
        if (position.isValid()) {
            const ServiceItem &item = service().items.at(position.item);
            map.insert(QStringLiteral("bandSlide"), SlideResolver::resolveBand(item.slides.at(position.slide), themeStyleFor(item),
                                                                               [this](const QString &mediaId) { return lookupMedia(mediaId); }));
            map.insert(QStringLiteral("bandLabel"), tr("%1 — %2").arg(item.title, item.slides.at(position.slide).label));
        }
    }
    const SceneOverlay *ticker = scene.overlay(Scenes::kTickerId);
    map.insert(QStringLiteral("tickerShown"), ticker && ticker->on);
    const SceneOverlay *pip = scene.overlay(Scenes::kPipId);
    if (pip && pip->on) {
        const QJsonObject source = pip->params.value(QStringLiteral("source")).toObject();
        const QJsonObject rect = pip->params.value(QStringLiteral("rect")).toObject();
        map.insert(QStringLiteral("pip"), source.value(QStringLiteral("kind")).toString() == QLatin1String("camera")
                                              ? cameraDescription(source.value(QStringLiteral("deviceId")).toString(), rect.value(QStringLiteral("x")).toDouble(),
                                                                  rect.value(QStringLiteral("y")).toDouble(), rect.value(QStringLiteral("w")).toDouble(),
                                                                  rect.value(QStringLiteral("h")).toDouble(), QStringLiteral("pip-camera-"))
                                              : pipDescription(source.value(QStringLiteral("mediaId")).toString(), rect));
    }
    const SceneOverlay *announcements = scene.overlay(Scenes::kAnnouncementsId);
    map.insert(QStringLiteral("announcementsShown"), announcements && announcements->on);
    return map;
}

void LiveSession::setTakeTransition(const QString &transition)
{
    static const QStringList known { QStringLiteral("slide"), QStringLiteral("cut"), QStringLiteral("fade") };
    if (!known.contains(transition) || transition == m_takeTransition)
        return;
    m_takeTransition = transition;
    notify();
}

std::optional<SceneChanges> LiveSession::changesFromRef(const QVariantMap &ref, QString *why, bool forPreview) const
{
    const QString track = ref.value(QStringLiteral("track")).toString();
    SceneChanges changes;
    if (track == QLatin1String("base")) {
        const QString kind = ref.value(QStringLiteral("kind"), QStringLiteral("slide")).toString();
        if (kind == QLatin1String("camera")) {
            SceneBase camera;
            camera.kind = SceneBase::Kind::Camera;
            camera.deviceId = ref.value(QStringLiteral("deviceId")).toString();
            const QString refusal = cameraRefusal(camera.deviceId);
            if (!refusal.isEmpty()) {
                *why = refusal;
                return std::nullopt;
            }
            changes.base = camera;
            return changes;
        }
        if (kind == QLatin1String("media")) {
            *why = tr("Un média de la bibliothèque passe en base une fois ajouté au déroulé, ou épinglé en fond du direct.");
            return std::nullopt;
        }
        if (kind != QLatin1String("slide")) {
            *why = tr("Élément de base inconnu : « %1 ».").arg(kind);
            return std::nullopt;
        }
        SceneBase base;
        base.kind = SceneBase::Kind::Slide;
        base.itemId = ref.value(QStringLiteral("itemId")).toString();
        const int item = ref.value(QStringLiteral("item"), -1).toInt();
        if (base.itemId.isEmpty() && item >= 0 && item < service().items.size())
            base.itemId = service().items.at(item).id;
        base.slide = ref.value(QStringLiteral("slide"), 0).toInt();
        if (!positionOfBase(base).isValid()) {
            *why = tr("Cette diapositive n'est pas dans le déroulé (ou c'est une section, sans diapositive).");
            return std::nullopt;
        }
        changes.base = base;
        return changes;
    }
    if (track == QLatin1String("overlay")) {
        const QString id = ref.value(QStringLiteral("id")).toString();
        SceneOverlay overlay;
        // La superposition connue : pour préparer, telle que PREVIEW la montre ; pour le direct, telle qu'elle est à
        // l'antenne (sinon telle que préparée, si elle n'y est pas encore).
        const Scene live = liveScene();
        const Scene preview = Scenes::composed(live, m_prepared);
        const SceneOverlay *first = forPreview ? preview.overlay(id) : live.overlay(id);
        const SceneOverlay *known = first ? first : (forPreview ? live.overlay(id) : preview.overlay(id));
        if (!ref.contains(QStringLiteral("kind")) && known) {
            overlay = *known;
            overlay.on = ref.value(QStringLiteral("on"), !known->on).toBool();
        } else {
            overlay.id = id;
            overlay.kind = ref.value(QStringLiteral("kind")).toString();
            if (overlay.kind.isEmpty() && id == Scenes::kAnnouncementsId)
                overlay.kind = QStringLiteral("announcement");
            if (overlay.kind.isEmpty() && id == Scenes::kTickerId)
                overlay.kind = QStringLiteral("ticker");
            if (overlay.kind.isEmpty() && id == Scenes::kBandId)
                overlay.kind = QStringLiteral("band");
            if (overlay.kind.isEmpty() && id == Scenes::kPipId)
                overlay.kind = QStringLiteral("pip");
            overlay.on = ref.value(QStringLiteral("on"), true).toBool();
            overlay.params = QJsonObject::fromVariantMap(ref.value(QStringLiteral("params")).toMap());
        }
        // Les sorties ne dessinent encore que la bande défilante et les annonces ; une superposition invisible
        // « à l'antenne » tromperait l'opérateur.
        if (overlay.kind == QLatin1String("band")) {
            // Le bandeau montre une diapositive du déroulé (par son index « item » ou son identifiant « itemId »).
            const int item = overlay.params.value(QStringLiteral("item")).toInt(-1);
            if (overlay.params.value(QStringLiteral("itemId")).toString().isEmpty() && item >= 0 && item < service().items.size())
                overlay.params.insert(QStringLiteral("itemId"), service().items.at(item).id);
            overlay.params.remove(QStringLiteral("item"));
            SceneBase source;
            source.kind = SceneBase::Kind::Slide;
            source.itemId = overlay.params.value(QStringLiteral("itemId")).toString();
            source.slide = overlay.params.value(QStringLiteral("slide")).toInt(0);
            if (!positionOfBase(source).isValid()) {
                *why = tr("Bandeau : il montre une diapositive du déroulé, et celle-ci n'y est pas (ou c'est une section).");
                return std::nullopt;
            }
            overlay.id = Scenes::kBandId;
            overlay = Scenes::normalized(overlay);
            changes.overlays.append(overlay);
            return changes;
        }
        if (overlay.kind == QLatin1String("pip")) {
            // Une image ou une vidéo de la bibliothèque (« mediaId », ou « source » { kind: media, mediaId }).
            const QString shortcut = overlay.params.value(QStringLiteral("mediaId")).toString();
            if (!shortcut.isEmpty()) {
                overlay.params.insert(QStringLiteral("source"), QJsonObject { { QStringLiteral("kind"), QStringLiteral("media") },
                                                                              { QStringLiteral("mediaId"), shortcut } });
                overlay.params.remove(QStringLiteral("mediaId"));
            }
            const QJsonObject source = overlay.params.value(QStringLiteral("source")).toObject();
            const bool camera = source.value(QStringLiteral("kind")).toString() == QLatin1String("camera");
            const QString refusal = camera ? cameraRefusal(source.value(QStringLiteral("deviceId")).toString())
                                           : pipRefusal(source.value(QStringLiteral("mediaId")).toString());
            if (!refusal.isEmpty()) {
                *why = refusal;
                return std::nullopt;
            }
            overlay.id = Scenes::kPipId;
            overlay = Scenes::normalized(overlay);
            changes.overlays.append(overlay);
            return changes;
        }
        if (overlay.kind != QLatin1String("ticker") && overlay.kind != QLatin1String("announcement")) {
            *why = tr("La superposition « %1 » n'est pas encore dessinée par les sorties : rien n'est envoyé.")
                       .arg(overlay.kind.isEmpty() ? id : overlay.kind);
            return std::nullopt;
        }
        overlay.id = overlay.kind == QLatin1String("ticker") ? Scenes::kTickerId : Scenes::kAnnouncementsId;
        if (overlay.kind == QLatin1String("announcement") && overlay.on && announcementSequence().isEmpty()) {
            *why = tr("Aucune annonce dans le déroulé : rien à lancer.");
            return std::nullopt;
        }
        overlay = Scenes::normalized(overlay);
        if (!Scenes::accepts(overlay, why))
            return std::nullopt;
        changes.overlays.append(overlay);
        return changes;
    }
    *why = tr("Geste de régie incompris : piste « %1 ».").arg(track);
    return std::nullopt;
}

bool LiveSession::sendToPreview(const QVariantMap &ref)
{
    QString why;
    const std::optional<SceneChanges> changes = changesFromRef(ref, &why, true);
    if (!changes) {
        logWarning(kCategory, why);
        return false;
    }
    if (changes->base)
        m_prepared = Scenes::preparedBase(m_prepared, *changes->base);
    for (const SceneOverlay &overlay : changes->overlays)
        m_prepared = Scenes::preparedOverlay(m_prepared, overlay);
    rebuildModels();
    notify();
    return true;
}

bool LiveSession::sendDirectToLive(const QVariantMap &ref)
{
    QString why;
    const std::optional<SceneChanges> changes = changesFromRef(ref, &why, false);
    if (!changes) {
        logWarning(kCategory, why);
        return false;
    }
    return applyToLive(Scenes::composed(liveScene(), *changes));
}

bool LiveSession::takePreviewToLive()
{
    const Scene target = previewScene();
    if (target == liveScene()) {
        logWarning(kCategory, tr("Rien de préparé, et rien après dans le déroulé : l'antenne ne change pas."));
        return false;
    }
    const SceneChanges prepared = m_prepared;
    m_prepared = {};
    if (!applyToLive(target)) {
        m_prepared = prepared;
        notify();
        return false;
    }
    rebuildModels();
    notify();
    return true;
}

void LiveSession::clearPreview()
{
    if (m_prepared.isEmpty())
        return;
    m_prepared = {};
    rebuildModels();
    notify();
}

bool LiveSession::clearLayer(const QString &layer)
{
    if (layer == QLatin1String("text")) {
        setTextCleared(true);
    } else if (layer == QLatin1String("media")) {
        setMediaCleared(true);
    } else if (layer == QLatin1String("base")) {
        setTextCleared(true);
        setMediaCleared(true);
    } else if (layer == QLatin1String("all")) {
        clearAll();
    } else if (layer == Scenes::kTickerId) {
        return setTickerShown(false) || !m_mix.ticker.shown;
    } else if (layer == Scenes::kAnnouncementsId) {
        clearAnnouncements();
    } else if (layer == Scenes::kBandId) {
        hideBand();
    } else if (layer == Scenes::kPipId) {
        hidePip();
    } else {
        logWarning(kCategory, tr("Calque inconnu : « %1 ».").arg(layer));
        return false;
    }
    return true;
}

bool LiveSession::applyToLive(const Scene &target)
{
    const Scene live = liveScene();
    if (target.base != live.base && target.base.kind == SceneBase::Kind::Camera) {
        if (!showCameraBase(target.base.deviceId))
            return false;
    } else if (target.base != live.base) {
        const Position position = positionOfBase(target.base);
        if (!position.isValid())
            return false;
        m_transitionOverride = m_takeTransition;
        const bool moved = movePointer(position);
        m_transitionOverride.clear();
        if (!moved)
            return false;
    }
    if (target.pinnedBackground != liveScene().pinnedBackground) {
        if (target.pinnedBackground.isEmpty())
            unpinBackground();
        else if (!pinBackground(target.pinnedBackground))
            return false;
    }
    if (target.textCleared != m_mix.content.cleared)
        setTextCleared(target.textCleared);
    if (target.mediaCleared != m_mix.background.cleared)
        setMediaCleared(target.mediaCleared);
    for (const SceneOverlay &overlay : target.overlays) {
        if (overlay.kind == QLatin1String("pip")) {
            const QJsonObject rect = overlay.params.value(QStringLiteral("rect")).toObject();
            setPipRect(rect.value(QStringLiteral("x")).toDouble(m_mix.pip.x), rect.value(QStringLiteral("y")).toDouble(m_mix.pip.y),
                       rect.value(QStringLiteral("w")).toDouble(m_mix.pip.w), rect.value(QStringLiteral("h")).toDouble(m_mix.pip.h));
            const QJsonObject source = overlay.params.value(QStringLiteral("source")).toObject();
            if (!overlay.on)
                hidePip();
            else if (source.value(QStringLiteral("kind")).toString() == QLatin1String("camera"))
                showPipCamera(source.value(QStringLiteral("deviceId")).toString());
            else
                showPip(source.value(QStringLiteral("mediaId")).toString());
        } else if (overlay.kind == QLatin1String("band")) {
            SceneBase source;
            source.kind = SceneBase::Kind::Slide;
            source.itemId = overlay.params.value(QStringLiteral("itemId")).toString();
            source.slide = overlay.params.value(QStringLiteral("slide")).toInt(0);
            const Position position = positionOfBase(source);
            if (overlay.on && position.isValid())
                showBand(position.item, position.slide);
            else if (!overlay.on)
                hideBand();
        } else if (overlay.kind == QLatin1String("ticker")) {
            applyTickerOverlay(overlay);
        } else if (overlay.kind == QLatin1String("announcement")) {
            if (overlay.on && !m_mix.overlay.announcements)
                startAnnouncements();
            else if (!overlay.on && m_mix.overlay.announcements)
                clearAnnouncements();
        }
    }
    notify();
    return true;
}

void LiveSession::applyTickerOverlay(const SceneOverlay &overlay)
{
    QStringList messages;
    for (const QJsonValue &message : overlay.params.value(QStringLiteral("messages")).toArray())
        messages << message.toString();
    if (messages != m_mix.ticker.messages)
        setTickerMessages(messages.join(QLatin1Char('\n')));
    const QJsonObject current = m_mix.toJson().value(QStringLiteral("ticker")).toObject();
    for (const QString &key : { QStringLiteral("speed"), QStringLiteral("position"), QStringLiteral("size"), QStringLiteral("color"),
                                QStringLiteral("background"), QStringLiteral("backgroundOpacity") }) {
        if (overlay.params.contains(key) && overlay.params.value(key) != current.value(key))
            setTickerOption(key, overlay.params.value(key).toVariant());
    }
    if (overlay.on != m_mix.ticker.shown)
        setTickerShown(overlay.on);
}

// --- Sécurités --------------------------------------------------------------------------

void LiveSession::setBlack(bool on)
{
    if (m_mix.black == on)
        return;
    m_mix.black = on;
    logInfo(kCategory, on ? tr("Écran noir activé — le contenu est conservé derrière le noir.")
                          : tr("Écran noir retiré — contenu précédent restauré."));
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

void LiveSession::toggleBlack()
{
    setBlack(!m_mix.black);
}

void LiveSession::setSafety(bool on)
{
    if (m_mix.safety == on)
        return;
    m_mix.safety = on;
    logInfo(kCategory, on ? tr("Diapositive de sécurité affichée.") : tr("Diapositive de sécurité retirée."));
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

void LiveSession::toggleSafety()
{
    setSafety(!m_mix.safety);
}

void LiveSession::setTextCleared(bool on)
{
    if (m_mix.content.cleared == on)
        return;
    m_mix.content.cleared = on;
    logInfo(kCategory, on ? tr("Calque texte effacé.") : tr("Calque texte rétabli."));
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

void LiveSession::setMediaCleared(bool on)
{
    if (m_mix.background.cleared == on)
        return;
    m_mix.background.cleared = on;
    logInfo(kCategory, on ? tr("Média retiré de l'antenne et arrêté.") : tr("Média rétabli."));
    updateMedia();
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

QVariantMap LiveSession::mixMap() const
{
    QVariantMap map = m_mix.toJson().toVariantMap();
    QVariantMap shown;
    for (const QString &channel : Mix::channels())
        shown.insert(channel, Mix::isShown(m_mix, channel));
    map.insert(QStringLiteral("shown"), shown);
    return map;
}

bool LiveSession::setChannelShown(const QString &channel, bool shown)
{
    if (channel == QLatin1String("background"))
        setMediaCleared(!shown);
    else if (channel == QLatin1String("content"))
        setTextCleared(!shown);
    else if (channel == QLatin1String("announcements"))
        return shown ? startAnnouncements() : (clearAnnouncements(), true);
    else if (channel == QLatin1String("ticker"))
        return setTickerShown(shown);
    else if (channel == QLatin1String("pip")) {
        if (!shown) {
            hidePip();
            return true;
        }
        return m_mix.pip.cameraId.isEmpty() ? showPip(m_mix.pip.mediaId) : showPipCamera(m_mix.pip.cameraId);
    }
    else if (channel == QLatin1String("band")) {
        if (!shown) {
            hideBand();
            return true;
        }
        // Rend le dernier bandeau montré, s'il est encore au déroulé.
        SceneBase source;
        source.kind = SceneBase::Kind::Slide;
        source.itemId = m_mix.band.itemId;
        source.slide = m_mix.band.slide;
        const Position found = positionOfBase(source);
        return found.isValid() && showBand(found.item, found.slide);
    }
    else if (channel == QLatin1String("safety"))
        setSafety(shown);
    else if (channel == QLatin1String("black"))
        setBlack(shown);
    else
        return false;
    return true;
}

void LiveSession::clearAll()
{
    // « Effacer tout » : plus de texte ni de média à l'antenne, sécurités
    // levées. Le déroulé et la position ne changent pas.
    m_mix = Mix::clearedAll(m_mix);
    m_announcementTimer.stop();
    logInfo(kCategory, tr("Effacer tout : sortie vidée, déroulé et position conservés."));
    updateMedia();
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

// --- Calque des annonces ------------------------------------------------------------------

QList<LiveSession::Position> LiveSession::announcementSequence() const
{
    QList<Position> positions;
    const auto &items = service().items;
    for (int i = 0; i < items.size(); ++i) {
        const ServiceItem &item = items.at(i);
        if (item.hidden || item.kind != QLatin1String("announcement"))
            continue;
        for (int s = 0; s < item.slides.size(); ++s)
            positions.append({ i, s });
    }
    return positions;
}

QVariantMap LiveSession::announcementSlide() const
{
    return m_mix.overlay.announcements ? m_announcementResolved : QVariantMap();
}

QString LiveSession::announcementLabel() const
{
    if (!m_mix.overlay.announcements)
        return {};
    const QList<Position> all = announcementSequence();
    const Position current = positionOf(m_announcementItemId, m_announcementSlideId);
    const qsizetype index = all.indexOf(current);
    const QString title = current.isValid() ? service().items.at(current.item).title : QString();
    return tr("%1 · %2/%3").arg(title).arg(index + 1).arg(all.size());
}

void LiveSession::showAnnouncement(const Position &position)
{
    const ServiceItem &item = service().items.at(position.item);
    m_announcementItemId = item.id;
    m_announcementSlideId = item.slides.at(position.slide).id;
    m_announcementResolved = resolveAt(position);
    const int seconds = item.durationSec >= 3 && item.durationSec <= 120 ? item.durationSec : kAnnouncementSeconds;
    m_announcementTimer.start(seconds * 1000);
}

bool LiveSession::startAnnouncements()
{
    if (m_mix.overlay.announcements) {
        nextAnnouncement();
        return true;
    }
    const QList<Position> all = announcementSequence();
    if (all.isEmpty()) {
        logWarning(kCategory, tr("Aucune annonce dans le déroulé : rien à lancer."));
        return false;
    }
    m_mix.overlay.announcements = true;
    showAnnouncement(all.constFirst());
    logInfo(kCategory, tr("Annonces lancées par-dessus le programme : %n annonce(s) en boucle.", "", int(all.size())));
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
    return true;
}

void LiveSession::nextAnnouncement()
{
    if (!m_mix.overlay.announcements)
        return;
    const QList<Position> all = announcementSequence();
    if (all.isEmpty()) {
        clearAnnouncements();
        return;
    }
    const qsizetype index = all.indexOf(positionOf(m_announcementItemId, m_announcementSlideId));
    showAnnouncement(all.at((index + 1) % all.size()));
    notify();
}

void LiveSession::clearAnnouncements()
{
    if (!m_mix.overlay.announcements)
        return;
    m_mix.overlay.announcements = false;
    m_announcementTimer.stop();
    m_announcementResolved.clear();
    logInfo(kCategory, tr("Annonces effacées : le programme est rendu tel qu'il était."));
    persistSession();   // l'état des canaux revient avec une reprise après arrêt
    notify();
}

void LiveSession::followAnnouncements()
{
    // Le déroulé a changé : l'annonce affichée suit ses retouches ; retirée, masquée ou changée de nature,
    // la boucle passe à la première annonce restante, ou s'arrête s'il n'y en a plus.
    if (!m_mix.overlay.announcements)
        return;
    const QList<Position> all = announcementSequence();
    const Position current = positionOf(m_announcementItemId, m_announcementSlideId);
    if (all.isEmpty()) {
        m_mix.overlay.announcements = false;
        m_announcementTimer.stop();
        m_announcementResolved.clear();
        logWarning(kCategory, tr("Plus aucune annonce dans le déroulé : calque des annonces effacé."));
    } else if (all.contains(current)) {
        m_announcementResolved = resolveAt(current);
    } else {
        // Diapositive remplacée dans la même annonce : on y reste ; sinon, première annonce restante.
        const int item = service().indexOfItem(m_announcementItemId);
        const auto sameItem = std::find_if(all.cbegin(), all.cend(), [item](const Position &p) { return p.item == item; });
        showAnnouncement(sameItem != all.cend() ? *sameItem : all.constFirst());
    }
}

void LiveSession::setRehearsal(bool on)
{
    if (m_rehearsal == on)
        return;
    m_rehearsal = on;
    if (on) {
        logInfo(kCategory, tr("Mode répétition activé : les sorties publiques restent sur le programme en cours."));
    } else {
        // Fin de répétition : le pointeur revient sur ce qui est réellement à l'antenne.
        m_pointerItemId = m_programItemId;
        m_pointerSlideId = m_programSlideId;
        m_lastPointer = pointer();
        logInfo(kCategory, tr("Mode répétition terminé : retour à la position du direct."));
    }
    rebuildModels();
    notify();
}

// --- Média ----------------------------------------------------------------------------------

void LiveSession::setSequencePlayer(SequencePlayer *player)
{
    m_sequence = player;
    if (m_sequence)
        connect(m_sequence, &SequencePlayer::finished, this, &LiveSession::onSequenceFinished);
}

void LiveSession::updateSequence()
{
    if (!m_sequence)
        return;
    // « Effacer média » coupe le son de la séquence ; ses images se masquent dans la vue.
    m_sequence->setSilenced(m_mix.background.cleared);
    if (m_programResolved.value(QStringLiteral("layout")).toString() != QLatin1String("sequence")) {
        m_sequence->unload();
        m_sequenceResolved.clear();
        m_sequenceSince = 0;
        return;
    }
    if (m_sequence->isLoaded() && m_sequenceSince == m_programSince) {
        // Même envoi : une retouche appliquée au direct garde l'instant et l'état de lecture.
        if (m_sequenceResolved != m_programResolved) {
            m_sequence->load(m_programResolved, true);
            m_sequenceResolved = m_programResolved;
        }
        return;
    }
    // Nouvel envoi au programme : la séquence part du début.
    m_sequence->load(m_programResolved);
    m_sequenceResolved = m_programResolved;
    m_sequenceSince = m_programSince;
    m_sequence->play();
}

void LiveSession::onSequenceFinished()
{
    // Le conducteur garde la main : seule la règle de fin « next », posée par l'opérateur, fait avancer.
    if (m_sequence && m_sequence->endAction() == QLatin1String("next") && !m_rehearsal && hasNext()) {
        logInfo(kCategory, tr("Fin de la séquence : passage à l'élément suivant, comme prévu dans sa règle de fin."));
        next();
    }
}

void LiveSession::updateMedia()
{
    updateSequence();
    if (!m_media)
        return;

    QString mediaId;
    // Le média de la diapositive : son fond vidéo ou son, sinon son objet vidéo. Un fond épinglé prend sa place :
    // il reste chargé d'une diapositive à l'autre, la lecture continue.
    QVariantMap playable = SlideResolver::playableMedia(m_programResolved);
    if (m_mix.background.isPinned()) {
        const MediaAsset pinned = lookupMedia(m_mix.background.mediaId);
        playable = { { QStringLiteral("mediaId"), pinned.kind == QLatin1String("video") ? pinned.id : QString() },
                     { QStringLiteral("loop"), true }, { QStringLiteral("missing"), !pinned.exists() } };
    }
    // Une caméra en base remplace la diapositive : son média ne joue pas dessous.
    if (!m_mix.background.cleared && m_mix.background.cameraId.isEmpty() && !playable.value(QStringLiteral("missing")).toBool())
        mediaId = playable.value(QStringLiteral("mediaId")).toString();

    if (mediaId == m_loadedMediaId) {
        // Même média : rien n'est rechargé, la lecture continue pendant qu'on retouche la diapositive.
        // Seule la boucle d'un fond vidéo, si elle vient d'être réglée, s'applique tout de suite.
        if (!mediaId.isEmpty() && playable.contains(QStringLiteral("loop")))
            m_media->setLooping(playable.value(QStringLiteral("loop")).toBool());
        return;
    }
    m_loadedMediaId = mediaId;
    m_autoplayPending = false;

    if (mediaId.isEmpty()) {
        m_mediaEndAction.clear();
        m_media->unload();
        return;
    }

    const MediaAsset asset = lookupMedia(mediaId);
    QJsonObject payload;
    const int item = service().indexOfItem(m_programItemId);
    if (item >= 0)
        payload = service().items.at(item).payload;

    // Un fond vidéo dit lui-même s'il tourne en boucle ; le média d'un élément « média » suit le réglage de l'élément.
    m_media->setLooping(playable.contains(QStringLiteral("loop")) ? playable.value(QStringLiteral("loop")).toBool()
                                                                  : payload.value(QStringLiteral("loop")).toBool(false));
    // Point d'entrée et fin du clip : réglés sur le fond (ou l'objet), sinon sur l'élément « média ».
    m_media->setStartPosition(playable.contains(QStringLiteral("startMs")) ? playable.value(QStringLiteral("startMs")).toLongLong()
                                                                           : payload.value(QStringLiteral("startMs")).toInteger(0));
    const QString endAction = playable.contains(QStringLiteral("endAction")) ? playable.value(QStringLiteral("endAction")).toString()
                                                                             : payload.value(QStringLiteral("endAction")).toString();
    // Par défaut : un élément « média » finit au noir (pas d'image figée) ; un fond garde sa dernière image.
    m_mediaEndAction = SlideResolver::isEndAction(endAction) ? endAction
                     : (m_programResolved.value(QStringLiteral("layout")).toString() == QLatin1String("media") ? QStringLiteral("black")
                                                                                                                : QStringLiteral("hold"));
    m_autoplayPending = payload.value(QStringLiteral("autoplay")).toBool(true);
    m_media->load(QUrl::fromLocalFile(asset.path));
}

// --- Sélection -----------------------------------------------------------------------------

int LiveSession::selectedItem() const
{
    return service().indexOfItem(m_selectedItemId);
}

int LiveSession::selectedSlide() const
{
    return positionOf(m_selectedItemId, m_selectedSlideId).slide;
}

QString LiveSession::selectedItemTitle() const
{
    const int item = selectedItem();
    return item >= 0 ? service().items.at(item).title : QString();
}

QString LiveSession::selectedItemKind() const
{
    const int item = selectedItem();
    return item >= 0 ? service().items.at(item).kind : QString();
}

void LiveSession::selectItem(int item)
{
    if (item < 0 || item >= service().items.size())
        return;
    const ServiceItem &selected = service().items.at(item);
    if (m_selectedItemId == selected.id)
        return;
    m_selectedItemId = selected.id;
    m_selectedSlideId = selected.slides.isEmpty() ? QString() : selected.slides.constFirst().id;
    rebuildModels();
    notify();
}

void LiveSession::selectSlide(int item, int slide)
{
    if (item < 0 || item >= service().items.size())
        return;
    const ServiceItem &selected = service().items.at(item);
    if (slide < 0 || slide >= selected.slides.size())
        return;
    if (m_selectedItemId == selected.id && m_selectedSlideId == selected.slides.at(slide).id)
        return;
    m_selectedItemId = selected.id;
    m_selectedSlideId = selected.slides.at(slide).id;
    rebuildModels();
    notify();
}

// --- Suivi des modifications du déroulé -----------------------------------------------------

void LiveSession::refreshAfterDocumentChange()
{
    // Une retouche de la diapositive au programme reste HORS ANTENNE : la sortie garde la version
    // envoyée jusqu'à « Appliquer au direct » ou un nouvel envoi. On note seulement qu'elle diffère.
    // Si la diapositive a été retirée du déroulé, ce qui est affiché reste affiché jusqu'au prochain envoi.
    const Position program = positionOf(m_programItemId, m_programSlideId);
    m_programPending = program.isValid() && resolveAt(program) != m_programResolved;

    // Le pointeur suit sa diapositive quand le déroulé est réorganisé.
    const Position current = pointer();
    if (current.isValid()) {
        m_lastPointer = current;
    } else if (m_lastPointer.isValid()) {
        const int item = service().indexOfItem(m_pointerItemId);
        if (item >= 0)
            m_lastPointer.item = item;   // seule la diapositive a disparu : on reste dans l'élément
        else
            m_lastPointer.slide = 0;     // l'élément entier a disparu : le suivant a pris son index
    }

    // Sélection : si l'élément sélectionné a disparu, on prend le premier.
    if (service().indexOfItem(m_selectedItemId) < 0) {
        m_selectedItemId.clear();
        m_selectedSlideId.clear();
        if (!service().items.isEmpty()) {
            const ServiceItem &first = service().items.constFirst();
            m_selectedItemId = first.id;
            m_selectedSlideId = first.slides.isEmpty() ? QString() : first.slides.constFirst().id;
        }
    } else if (!positionOf(m_selectedItemId, m_selectedSlideId).isValid()) {
        const ServiceItem &item = service().items.at(service().indexOfItem(m_selectedItemId));
        m_selectedSlideId = item.slides.isEmpty() ? QString() : item.slides.constFirst().id;
    }

    updateMedia();
    followAnnouncements();
    rebuildModels();
    notify();
}

void LiveSession::rebuildModels()
{
    const Position current = pointer();
    const Position upcoming = upcomingPosition();
    const int selected = selectedItem();
    const auto &items = service().items;

    QVariantList rundownRows;
    for (int i = 0; i < items.size(); ++i) {
        const ServiceItem &item = items.at(i);

        QString warning;
        const QString mediaId = item.payload.value(QStringLiteral("mediaId")).toString();
        if (!mediaId.isEmpty()) {
            const MediaAsset asset = lookupMedia(mediaId);
            if (asset.id.isEmpty())
                warning = tr("Média retiré de la bibliothèque");
            else if (!asset.exists())
                warning = tr("Fichier manquant : %1").arg(asset.path);
        }

        QVariantMap row;
        row.insert(QStringLiteral("itemId"), item.id);
        row.insert(QStringLiteral("index"), i);
        row.insert(QStringLiteral("kind"), item.kind);
        row.insert(QStringLiteral("kindLabel"), itemKindLabel(item.kind));
        row.insert(QStringLiteral("title"), item.title);
        row.insert(QStringLiteral("hidden"), item.hidden);
        row.insert(QStringLiteral("slideCount"), int(item.slides.size()));
        row.insert(QStringLiteral("duration"), item.durationSec);
        row.insert(QStringLiteral("notes"), item.notes);
        row.insert(QStringLiteral("live"), current.item == i);
        row.insert(QStringLiteral("next"), upcoming.item == i && current.item != i);
        row.insert(QStringLiteral("selected"), selected == i);
        row.insert(QStringLiteral("warning"), warning);
        rundownRows.append(row);
    }
    m_rundownModel.sync(rundownRows);

    QVariantList slideRows;
    if (selected >= 0) {
        const ServiceItem &item = items.at(selected);
        const QJsonObject style = themeStyleFor(item);
        const int selectedSlideIndex = selectedSlide();
        for (int s = 0; s < item.slides.size(); ++s) {
            const Slide &slide = item.slides.at(s);
            QVariantMap row;
            row.insert(QStringLiteral("slideId"), slide.id);
            row.insert(QStringLiteral("index"), s);
            row.insert(QStringLiteral("label"), slide.label);
            row.insert(QStringLiteral("notes"), slide.notes);
            row.insert(QStringLiteral("slide"),
                       SlideResolver::resolve(slide, style, [this](const QString &id) { return lookupMedia(id); }));
            row.insert(QStringLiteral("live"), current.item == selected && current.slide == s);
            row.insert(QStringLiteral("next"), upcoming.item == selected && upcoming.slide == s);
            row.insert(QStringLiteral("selected"), selectedSlideIndex == s);
            slideRows.append(row);
        }
    }
    m_slidesModel.sync(slideRows);
}

// --- Télécommandes ----------------------------------------------------------------------------

QJsonObject LiveSession::snapshot() const
{
    const Position current = pointer();
    const QVariantMap shown = currentSlide();

    QJsonArray rundownArray;
    const auto &items = service().items;
    for (const ServiceItem &item : items) {
        rundownArray.append(QJsonObject {
            { QStringLiteral("title"), item.title },
            { QStringLiteral("kind"), item.kind },
            { QStringLiteral("slideCount"), int(item.slides.size()) },
            { QStringLiteral("hidden"), item.hidden },
        });
    }

    return {
        { QStringLiteral("serviceOpen"), isServiceOpen() },
        { QStringLiteral("serviceName"), serviceName() },
        { QStringLiteral("serviceStatus"), serviceStatus() },
        { QStringLiteral("onAir"), isOnAir() },
        { QStringLiteral("rehearsal"), m_rehearsal },
        { QStringLiteral("itemIndex"), current.item },
        { QStringLiteral("slideIndex"), current.slide },
        { QStringLiteral("itemTitle"), liveItemTitle() },
        { QStringLiteral("slideLabel"), liveSlideLabel() },
        { QStringLiteral("slideText"), shown.value(QStringLiteral("plainText")).toString() },
        { QStringLiteral("nextLabel"), nextLabel() },
        { QStringLiteral("hasNext"), hasNext() },
        { QStringLiteral("hasPrevious"), hasPrevious() },
        { QStringLiteral("black"), m_mix.black },
        { QStringLiteral("safety"), m_mix.safety },
        { QStringLiteral("textCleared"), m_mix.content.cleared },
        { QStringLiteral("mediaCleared"), m_mix.background.cleared },
        { QStringLiteral("announcements"), m_mix.overlay.announcements },
        { QStringLiteral("announcementLabel"), announcementLabel() },
        { QStringLiteral("rundown"), rundownArray },
    };
}

} // namespace lyne
