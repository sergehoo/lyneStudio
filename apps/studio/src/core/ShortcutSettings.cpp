#include "core/ShortcutSettings.h"

#include "core/Journal.h"
#include "data/Library.h"

#include <QJsonObject>
#include <QKeySequence>

namespace lyne {

namespace {
const QString kSettingKey = QStringLiteral("shortcuts");
}

ShortcutSettings::ShortcutSettings(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
    const auto add = [this](const char *key, const QString &label, const char *sequence) {
        m_actions.append({ QString::fromLatin1(key), label, QString::fromLatin1(sequence), QString::fromLatin1(sequence) });
    };
    add("next", tr("Diapositive suivante"), "Right");
    add("nextAlt", tr("Diapositive suivante (autre touche)"), "PgDown");
    add("previous", tr("Diapositive précédente"), "Left");
    add("previousAlt", tr("Diapositive précédente (autre touche)"), "PgUp");
    add("black", tr("Écran noir"), "F12");
    add("safety", tr("Diapositive de sécurité"), "F9");
    add("sendLive", tr("Envoyer la sélection en direct"), "Ctrl+Return");
    add("rehearsal", tr("Mode répétition"), "Ctrl+R");
    add("clearText", tr("Effacer le calque texte"), "Ctrl+T");
    add("clearMedia", tr("Effacer le calque média"), "Ctrl+Shift+M");
    add("announcements", tr("Lancer les annonces, puis annonce suivante"), "Ctrl+Shift+A");
    add("clearAnnouncements", tr("Effacer les annonces"), "Ctrl+Alt+A");
    add("clearAll", tr("Effacer tout"), "Ctrl+Shift+Backspace");
    add("playPause", tr("Lecture / pause du média"), "Ctrl+Space");
}

void ShortcutSettings::load()
{
    const QJsonObject stored = m_library->settingObject(kSettingKey);
    for (Action &action : m_actions) {
        const QString sequence = stored.value(action.key).toString();
        if (!sequence.isEmpty() && !QKeySequence::fromString(sequence, QKeySequence::PortableText).isEmpty())
            action.sequence = sequence;
    }
    emit changed();
}

QString ShortcutSettings::displayText(const QString &sequence)
{
    QString text = QKeySequence::fromString(sequence, QKeySequence::PortableText).toString(QKeySequence::NativeText);
    // Noms de touches que le système laisse en anglais : dits comme sur un clavier français.
    static const QList<QPair<QString, QString>> names {
        { QStringLiteral("Space"), QStringLiteral("Espace") },       { QStringLiteral("Return"), QStringLiteral("Entrée") },
        { QStringLiteral("Enter"), QStringLiteral("Entrée") },       { QStringLiteral("Escape"), QStringLiteral("Échap") },
        { QStringLiteral("Esc"), QStringLiteral("Échap") },          { QStringLiteral("Backspace"), QStringLiteral("Retour arrière") },
        { QStringLiteral("PgDown"), QStringLiteral("Page suivante") }, { QStringLiteral("PgUp"), QStringLiteral("Page précédente") },
        { QStringLiteral("Right"), QStringLiteral("→") },            { QStringLiteral("Left"), QStringLiteral("←") },
        { QStringLiteral("Up"), QStringLiteral("↑") },               { QStringLiteral("Down"), QStringLiteral("↓") },
        { QStringLiteral("Del"), QStringLiteral("Suppr") },          { QStringLiteral("Shift"), QStringLiteral("Maj") },
    };
    QStringList keys = text.split(QLatin1Char('+'), Qt::KeepEmptyParts);
    for (QString &key : keys) {
        for (const auto &name : names) {
            if (key == name.first)
                key = name.second;
        }
    }
    return keys.join(QLatin1Char('+'));
}

QVariantList ShortcutSettings::actions() const
{
    QVariantList list;
    for (const Action &action : m_actions) {
        list.append(QVariantMap {
            { QStringLiteral("key"), action.key },
            { QStringLiteral("label"), action.label },
            { QStringLiteral("sequence"), action.sequence },
            { QStringLiteral("defaultSequence"), action.defaultSequence },
            { QStringLiteral("display"), displayText(action.sequence) },
        });
    }
    return list;
}

QVariantMap ShortcutSettings::sequences() const
{
    QVariantMap map;
    for (const Action &action : m_actions)
        map.insert(action.key, action.sequence);
    return map;
}

QVariantMap ShortcutSettings::labels() const
{
    QVariantMap map;
    for (const Action &action : m_actions)
        map.insert(action.key, displayText(action.sequence));
    return map;
}

QString ShortcutSettings::sequence(const QString &key) const
{
    for (const Action &action : m_actions) {
        if (action.key == key)
            return action.sequence;
    }
    return {};
}

QString ShortcutSettings::setSequence(const QString &key, const QString &text)
{
    const QKeySequence parsed = QKeySequence::fromString(text.trimmed(), QKeySequence::PortableText);
    if (parsed.isEmpty() || parsed.toString(QKeySequence::PortableText).isEmpty())
        return tr("« %1 » n'est pas un raccourci reconnu. Exemples : F12, Ctrl+R, PgDown.").arg(text.trimmed());
    const QString normalized = parsed.toString(QKeySequence::PortableText);

    Action *target = nullptr;
    for (Action &action : m_actions) {
        if (action.key == key)
            target = &action;
        else if (QKeySequence::fromString(action.sequence, QKeySequence::PortableText) == parsed)
            return tr("%1 est déjà utilisé par « %2 ».").arg(displayText(normalized), action.label);
    }
    if (!target)
        return tr("Action inconnue.");
    if (target->sequence == normalized)
        return {};

    target->sequence = normalized;
    logInfo(QStringLiteral("raccourcis"), tr("Raccourci modifié : %1 → %2").arg(target->label, displayText(normalized)));
    save();
    emit changed();
    return {};
}

void ShortcutSettings::reset()
{
    for (Action &action : m_actions)
        action.sequence = action.defaultSequence;
    logInfo(QStringLiteral("raccourcis"), tr("Raccourcis rétablis à leurs valeurs d'origine."));
    save();
    emit changed();
}

void ShortcutSettings::save()
{
    if (!m_library->isOpen())
        return;
    QJsonObject stored;
    for (const Action &action : m_actions) {
        if (action.sequence != action.defaultSequence)
            stored.insert(action.key, action.sequence);
    }
    m_library->setSettingObject(kSettingKey, stored);
}

} // namespace lyne
