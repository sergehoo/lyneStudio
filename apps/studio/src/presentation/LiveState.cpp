#include "presentation/LiveState.h"

#include "core/Journal.h"

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("direct");
}

LiveState::LiveState(QObject *parent)
    : QObject(parent)
{
    // Branché en premier : la révision est à jour avant que les vues réagissent.
    connect(this, &LiveState::changed, this, [this] { ++m_revision; });

    // Contenus de démonstration originaux, sans texte biblique ni parole de chant.
    m_slides = {
        { tr("Bienvenue"), tr("Le service commence dans quelques instants.") },
        { tr("Lyne Presenter"), tr("Preuve technique — sortie plein écran pilotée depuis la régie.") },
        { tr("Annonce"), tr("Répétition de l'équipe technique\nsamedi à 16 h, salle principale.") },
        { tr("Merci"), tr("À la semaine prochaine.") },
    };
}

QString LiveState::slideTitle() const
{
    return titleAt(m_index);
}

QString LiveState::slideBody() const
{
    return bodyAt(m_index);
}

QString LiveState::nextTitle() const
{
    return hasNext() ? titleAt(m_index + 1) : QString();
}

QString LiveState::nextBody() const
{
    return hasNext() ? bodyAt(m_index + 1) : QString();
}

QString LiveState::safetyTitle() const
{
    return tr("Un instant, s'il vous plaît");
}

QString LiveState::safetyBody() const
{
    return tr("La présentation reprend dans un moment.");
}

QString LiveState::titleAt(int index) const
{
    return (index >= 0 && index < m_slides.size()) ? m_slides.at(index).title : QString();
}

QString LiveState::bodyAt(int index) const
{
    return (index >= 0 && index < m_slides.size()) ? m_slides.at(index).body : QString();
}

bool LiveState::next()
{
    return goTo(m_index + 1);
}

bool LiveState::previous()
{
    return goTo(m_index - 1);
}

bool LiveState::goTo(int index)
{
    if (index < 0 || index >= m_slides.size())
        return false;

    const bool moved = (index != m_index);
    m_index = index;
    // Changer de diapositive réaffiche le texte s'il avait été effacé.
    const bool restoredText = m_textCleared;
    m_textCleared = false;
    if (moved || restoredText)
        emit changed();
    return true;
}

bool LiveState::setContentMode(const QString &mode)
{
    if (mode != QLatin1String("slide") && mode != QLatin1String("pattern") && mode != QLatin1String("video"))
        return false;
    if (m_mode == mode)
        return true;
    m_mode = mode;
    emit changed();
    return true;
}

void LiveState::setBlack(bool on)
{
    if (m_black == on)
        return;
    m_black = on;
    logInfo(kCategory, on ? tr("Écran noir activé — le contenu est conservé derrière le noir.")
                          : tr("Écran noir retiré — contenu précédent restauré."));
    emit changed();
}

void LiveState::toggleBlack()
{
    setBlack(!m_black);
}

void LiveState::setSafety(bool on)
{
    if (m_safety == on)
        return;
    m_safety = on;
    logInfo(kCategory, on ? tr("Diapositive de sécurité affichée.") : tr("Diapositive de sécurité retirée."));
    emit changed();
}

void LiveState::toggleSafety()
{
    setSafety(!m_safety);
}

void LiveState::setTextCleared(bool on)
{
    if (m_textCleared == on)
        return;
    m_textCleared = on;
    logInfo(kCategory, on ? tr("Calque texte effacé.") : tr("Calque texte rétabli."));
    emit changed();
}

void LiveState::clearAll()
{
    // « Effacer tout » : plus de texte, plus de mire ni de vidéo à l'écran,
    // et les sécurités sont levées. Les diapositives restent dans le déroulé.
    const bool wasDirty = !m_textCleared || m_mode != QLatin1String("slide") || m_black || m_safety;
    m_textCleared = true;
    m_mode = QStringLiteral("slide");
    m_black = false;
    m_safety = false;
    logInfo(kCategory, tr("Effacer tout : sortie vidée, déroulé conservé."));
    if (wasDirty)
        emit changed();
}

bool LiveState::setSlideText(int index, const QString &title, const QString &body)
{
    if (index < 0 || index >= m_slides.size())
        return false;
    Slide &slide = m_slides[index];
    if (slide.title == title && slide.body == body)
        return true;
    slide.title = title;
    slide.body = body;
    emit changed();
    return true;
}

QJsonObject LiveState::snapshot() const
{
    return {
        { QStringLiteral("slideIndex"), m_index },
        { QStringLiteral("slideCount"), slideCount() },
        { QStringLiteral("slideTitle"), slideTitle() },
        { QStringLiteral("slideBody"), slideBody() },
        { QStringLiteral("nextTitle"), nextTitle() },
        { QStringLiteral("hasNext"), hasNext() },
        { QStringLiteral("hasPrevious"), hasPrevious() },
        { QStringLiteral("contentMode"), m_mode },
        { QStringLiteral("black"), m_black },
        { QStringLiteral("safety"), m_safety },
        { QStringLiteral("textCleared"), m_textCleared },
    };
}

} // namespace lyne
