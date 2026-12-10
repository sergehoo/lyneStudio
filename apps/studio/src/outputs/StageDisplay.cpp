#include "outputs/StageDisplay.h"

#include "core/Journal.h"
#include "data/Library.h"

namespace lyne {

namespace {
const QString kSettingKey = QStringLiteral("stage.options");
}

StageDisplay::StageDisplay(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
}

void StageDisplay::load()
{
    const QJsonObject options = m_library->settingObject(kSettingKey);
    m_showCurrent = options.value(QStringLiteral("current")).toBool(true);
    m_showNext = options.value(QStringLiteral("next")).toBool(true);
    m_showNotes = options.value(QStringLiteral("notes")).toBool(true);
    m_showClock = options.value(QStringLiteral("clock")).toBool(true);
    m_showTimer = options.value(QStringLiteral("timer")).toBool(true);
    m_mirror = options.value(QStringLiteral("mirror")).toBool(false);
    emit changed();
}

void StageDisplay::set(bool &field, bool value)
{
    if (field == value)
        return;
    field = value;
    save();
    emit changed();
}

void StageDisplay::setMessage(const QString &message)
{
    const QString trimmed = message.trimmed();
    if (m_message == trimmed)
        return;
    m_message = trimmed;
    // Le message n'est pas conservé : il concerne l'instant présent.
    logInfo(QStringLiteral("retour scène"),
            trimmed.isEmpty() ? tr("Message de régie retiré du retour scène.")
                              : tr("Message de régie affiché sur le retour scène."));
    emit changed();
}

void StageDisplay::save()
{
    if (!m_library->isOpen())
        return;
    m_library->setSettingObject(kSettingKey, {
        { QStringLiteral("current"), m_showCurrent },
        { QStringLiteral("next"), m_showNext },
        { QStringLiteral("notes"), m_showNotes },
        { QStringLiteral("clock"), m_showClock },
        { QStringLiteral("timer"), m_showTimer },
        { QStringLiteral("mirror"), m_mirror },
    });
}

} // namespace lyne
