#include "outputs/ScreenConfig.h"

#include "core/Journal.h"
#include "data/Library.h"
#include "outputs/OutputController.h"
#include "outputs/ScreenManager.h"

#include <QWindow>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("écrans");
const QString kSettingApplied = QStringLiteral("screens.config");
const QString kSettingPrevious = QStringLiteral("screens.previous");
const QString kAudience = QStringLiteral("audience");
const QString kStage = QStringLiteral("stage");

// Nom lisible d'un écran absent, tiré de son identifiant (« nom|constructeur|modèle|série »).
QString nameFromId(const QString &screenId)
{
    return screenId.section(QLatin1Char('|'), 0, 0);
}
} // namespace

ScreenConfig::ScreenConfig(ScreenManager *screenManager, OutputController *audience, OutputController *stage,
                           OutputController *test, Library *library, QObject *parent)
    : QObject(parent)
    , m_screenManager(screenManager)
    , m_audience(audience)
    , m_stage(stage)
    , m_test(test)
    , m_library(library)
    , m_model({ QStringLiteral("screenId"), QStringLiteral("number"), QStringLiteral("name"), QStringLiteral("details"),
                QStringLiteral("resolution"), QStringLiteral("position"), QStringLiteral("primary"), QStringLiteral("role"),
                QStringLiteral("appliedRole"), QStringLiteral("isControl"), QStringLiteral("testing") },
              QStringLiteral("screenId"), this)
{
    m_testTimer.setSingleShot(true);
    m_testTimer.setInterval(kTestDurationMs);
    connect(&m_testTimer, &QTimer::timeout, this, &ScreenConfig::stopTest);

    const auto refresh = [this] {
        rebuildModel();
        emit changed();
    };
    connect(m_screenManager, &ScreenManager::countChanged, this, refresh);
    connect(m_audience, &OutputController::stateChanged, this, refresh);
    connect(m_stage, &OutputController::stateChanged, this, refresh);

    // Un écran prévu dans la configuration qui se branche plus tard reçoit sa sortie.
    connect(m_screenManager, &ScreenManager::screenConnected, this, [this](const ScreenInfo &info) {
        const QString role = m_applied.value(info.id);
        OutputController *controller = role == kAudience ? m_audience : (role == kStage ? m_stage : nullptr);
        if (!controller || controller->isActive() || controller->isTargetLost() || isControlScreen(info.id))
            return;
        const QString screenId = info.id;
        QTimer::singleShot(500, this, [this, controller, screenId] {
            if (!controller->isActive() && !controller->isTargetLost() && m_screenManager->screenById(screenId))
                controller->open(screenId, modeFor(screenId));
        });
    });

    rebuildModel();
}

void ScreenConfig::setControlWindow(QWindow *window)
{
    m_controlWindow = window;
    rebuildModel();
}

QString ScreenConfig::roleLabel(const QString &role)
{
    if (role == kAudience)
        return tr("Assemblée");
    if (role == kStage)
        return tr("Retour scène");
    return tr("Aucune fonction");
}

bool ScreenConfig::isControlScreen(const QString &screenId) const
{
    QScreen *screen = m_screenManager->screenById(screenId);
    return screen && m_controlWindow && m_controlWindow->screen() == screen;
}

QString ScreenConfig::modeFor(const QString &screenId) const
{
    // Sur l'écran de la régie, une sortie s'ouvre en fenêtre : on ne
    // recouvre jamais le poste de travail de l'opérateur depuis ce dialogue.
    return isControlScreen(screenId) ? QStringLiteral("windowed") : QStringLiteral("borderless");
}

QString ScreenConfig::screenFor(const Roles &roles, const QString &role) const
{
    return roles.key(role);
}

QString ScreenConfig::roleOf(const QString &screenId) const
{
    return m_pending.value(screenId, QStringLiteral("none"));
}

QString ScreenConfig::summary() const
{
    QStringList parts;
    for (const QString &role : { kAudience, kStage }) {
        const QString screenId = screenFor(m_applied, role);
        QString text;
        if (screenId.isEmpty())
            text = tr("aucun écran");
        else if (!m_screenManager->screenById(screenId))
            text = tr("« %1 » (absent)").arg(nameFromId(screenId));
        else
            text = m_screenManager->nameOf(screenId);
        parts << tr("%1 : %2").arg(roleLabel(role), text);
    }
    return parts.join(QStringLiteral("  ·  "));
}

void ScreenConfig::setRole(const QString &screenId, const QString &role)
{
    if (role != kAudience && role != kStage) {
        m_pending.remove(screenId);
    } else {
        // Un rôle n'appartient qu'à un écran : on le retire de l'ancien porteur.
        const QString previousHolder = screenFor(m_pending, role);
        if (!previousHolder.isEmpty() && previousHolder != screenId)
            m_pending.remove(previousHolder);
        m_pending.insert(screenId, role);
    }
    rebuildModel();
    emit changed();
}

bool ScreenConfig::apply()
{
    return applyRoles(m_pending, true);
}

void ScreenConfig::cancel()
{
    stopTest();
    if (m_pending == m_applied)
        return;
    m_pending = m_applied;
    m_lastMessage = tr("Modifications annulées : la configuration en service n'a pas changé.");
    rebuildModel();
    emit changed();
}

bool ScreenConfig::restorePrevious()
{
    if (!hasPrevious())
        return false;
    const Roles target = m_previous;
    const bool ok = applyRoles(target, true);
    if (ok)
        logInfo(kCategory, tr("Configuration d'écrans précédente restaurée."));
    return ok;
}

bool ScreenConfig::applyRoles(const Roles &roles, bool rememberPrevious)
{
    stopTest();
    if (rememberPrevious && roles != m_applied)
        m_previous = m_applied;

    bool ok = true;
    QStringList notes;

    const QList<QPair<QString, OutputController *>> channels { { kAudience, m_audience }, { kStage, m_stage } };
    for (const auto &channel : channels) {
        const QString &role = channel.first;
        OutputController *controller = channel.second;
        const QString screenId = screenFor(roles, role);

        if (screenId.isEmpty()) {
            if (controller->isActive() || controller->isTargetLost())
                controller->close();
            continue;
        }
        if (!m_screenManager->screenById(screenId)) {
            notes << tr("%1 : l'écran « %2 » est absent ; la sortie s'ouvrira quand il sera branché.")
                         .arg(roleLabel(role), nameFromId(screenId));
            if (controller->isActive())
                controller->close();
            continue;
        }

        const QString mode = modeFor(screenId);
        if (controller->isActive() && controller->targetScreenId() == screenId && controller->modeKey() == mode)
            continue;
        if (!controller->open(screenId, mode)) {
            ok = false;
            notes << tr("%1 : ouverture impossible sur « %2 ».").arg(roleLabel(role), m_screenManager->nameOf(screenId));
        } else if (mode == QLatin1String("windowed")) {
            notes << tr("%1 : ouverte en fenêtre, car cet écran est celui de la régie.").arg(roleLabel(role));
        }
    }

    m_applied = roles;
    m_pending = roles;
    m_lastMessage = notes.isEmpty() ? tr("Configuration appliquée.") : notes.join(QLatin1Char(' '));
    save();

    if (ok)
        logInfo(kCategory, tr("Configuration d'écrans appliquée — %1").arg(summary()));
    else
        logError(kCategory, tr("Configuration d'écrans appliquée avec des erreurs — %1").arg(m_lastMessage));

    rebuildModel();
    emit changed();
    return ok;
}

void ScreenConfig::test(const QString &screenId)
{
    stopTest();
    if (!m_screenManager->screenById(screenId))
        return;
    if (m_test->open(screenId, modeFor(screenId))) {
        m_testingScreenId = screenId;
        m_testTimer.start();
        logInfo(kCategory, tr("Mire de test affichée %1 s sur « %2 ».")
                               .arg(kTestDurationMs / 1000)
                               .arg(m_screenManager->nameOf(screenId)));
    }
    rebuildModel();
    emit changed();
}

void ScreenConfig::stopTest()
{
    m_testTimer.stop();
    if (m_testingScreenId.isEmpty() && !m_test->isActive())
        return;
    m_test->close();
    m_testingScreenId.clear();
    rebuildModel();
    emit changed();
}

void ScreenConfig::identify()
{
    m_audience->identifyScreens();
}

void ScreenConfig::restoreAtStartup()
{
    m_previous = fromJson(m_library->settingObject(kSettingPrevious));
    Roles saved = fromJson(m_library->settingObject(kSettingApplied));

    // On ne rouvre pas tout seul une sortie par-dessus le poste de l'opérateur.
    for (auto it = saved.begin(); it != saved.end();) {
        if (isControlScreen(it.key()))
            it = saved.erase(it);
        else
            ++it;
    }
    if (saved.isEmpty()) {
        rebuildModel();
        emit changed();
        return;
    }
    logInfo(kCategory, tr("Rétablissement de la configuration d'écrans enregistrée."));
    applyRoles(saved, false);
}

void ScreenConfig::rebuildModel()
{
    QVariantList rows;
    int number = 1;
    const auto screens = m_screenManager->screens();
    for (const ScreenInfo &info : screens) {
        QStringList details;
        if (!info.manufacturer.isEmpty())
            details << info.manufacturer;
        if (!info.model.isEmpty() && info.model != info.name)
            details << info.model;

        QVariantMap row;
        row.insert(QStringLiteral("screenId"), info.id);
        row.insert(QStringLiteral("number"), number++);
        row.insert(QStringLiteral("name"), info.name);
        row.insert(QStringLiteral("details"), details.join(QStringLiteral(" · ")));
        row.insert(QStringLiteral("resolution"), info.resolutionText());
        row.insert(QStringLiteral("position"), info.positionText());
        row.insert(QStringLiteral("primary"), info.primary);
        row.insert(QStringLiteral("role"), m_pending.value(info.id, QStringLiteral("none")));
        row.insert(QStringLiteral("appliedRole"), m_applied.value(info.id, QStringLiteral("none")));
        row.insert(QStringLiteral("isControl"), isControlScreen(info.id));
        row.insert(QStringLiteral("testing"), m_testingScreenId == info.id);
        rows.append(row);
    }
    m_model.sync(rows);
}

QJsonObject ScreenConfig::toJson(const Roles &roles)
{
    QJsonObject object;
    for (auto it = roles.cbegin(); it != roles.cend(); ++it)
        object.insert(it.key(), it.value());
    return object;
}

ScreenConfig::Roles ScreenConfig::fromJson(const QJsonObject &object)
{
    Roles roles;
    for (auto it = object.constBegin(); it != object.constEnd(); ++it) {
        const QString role = it.value().toString();
        if (role == kAudience || role == kStage)
            roles.insert(it.key(), role);
    }
    return roles;
}

void ScreenConfig::save()
{
    if (!m_library->isOpen())
        return;
    m_library->setSettingObject(kSettingApplied, toJson(m_applied));
    m_library->setSettingObject(kSettingPrevious, toJson(m_previous));
}

} // namespace lyne
