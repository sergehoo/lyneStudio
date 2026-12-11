#pragma once

#include "core/VariantListModel.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

class QWindow;

namespace lyne {

class Library;
class OutputController;
class ScreenManager;

// Configuration des écrans : à chaque écran sa fonction (Assemblée, Retour
// scène ou aucune). L'opérateur prépare une configuration, puis l'applique,
// l'annule ou revient à la précédente. Rien ne change à l'antenne tant qu'il
// n'a pas appliqué.
class ScreenConfig : public QObject
{
    Q_OBJECT
    Q_PROPERTY(lyne::VariantListModel *screens READ screens CONSTANT)
    Q_PROPERTY(bool dirty READ isDirty NOTIFY changed)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString lastMessage READ lastMessage NOTIFY changed)
    Q_PROPERTY(QString testingScreenId READ testingScreenId NOTIFY changed)

public:
    static constexpr int kTestDurationMs = 5000;

    ScreenConfig(ScreenManager *screenManager, OutputController *audience, OutputController *stage,
                 OutputController *test, Library *library, QObject *parent = nullptr);

    void setControlWindow(QWindow *window);

    VariantListModel *screens() { return &m_model; }
    bool isDirty() const { return m_pending != m_applied; }
    bool hasPrevious() const { return !m_previous.isEmpty() && m_previous != m_applied; }
    QString summary() const;
    QString lastMessage() const { return m_lastMessage; }
    QString testingScreenId() const { return m_testingScreenId; }

    // Rôles : "none", "audience", "stage". Un rôle ne va qu'à un écran à la fois.
    Q_INVOKABLE void setRole(const QString &screenId, const QString &role);
    Q_INVOKABLE QString roleOf(const QString &screenId) const;
    Q_INVOKABLE bool apply();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool restorePrevious();
    Q_INVOKABLE void test(const QString &screenId);
    Q_INVOKABLE void stopTest();
    Q_INVOKABLE void identify();

    // L'écran que la configuration appliquée donne à un rôle ("audience", "stage") ; vide s'il n'y en a pas.
    QString appliedScreenFor(const QString &role) const { return screenFor(m_applied, role); }

    // Au démarrage : rétablit la configuration enregistrée pour les écrans
    // présents, sans jamais recouvrir l'écran de la régie.
    void restoreAtStartup();

    static QString roleLabel(const QString &role);

signals:
    void changed();

private:
    using Roles = QHash<QString, QString>;  // identifiant d'écran → rôle

    bool applyRoles(const Roles &roles, bool rememberPrevious);
    QString screenFor(const Roles &roles, const QString &role) const;
    QString modeFor(const QString &screenId) const;
    bool isControlScreen(const QString &screenId) const;
    void rebuildModel();
    void save();
    static QJsonObject toJson(const Roles &roles);
    static Roles fromJson(const QJsonObject &object);

    ScreenManager *m_screenManager = nullptr;
    OutputController *m_audience = nullptr;
    OutputController *m_stage = nullptr;
    OutputController *m_test = nullptr;
    Library *m_library = nullptr;
    QWindow *m_controlWindow = nullptr;
    VariantListModel m_model;
    QTimer m_testTimer;
    Roles m_pending;
    Roles m_applied;
    Roles m_previous;
    QString m_lastMessage;
    QString m_testingScreenId;
};

} // namespace lyne
