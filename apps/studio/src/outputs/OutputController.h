#pragma once

#include "outputs/OutputRouting.h"
#include "outputs/OutputTap.h"

#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

class QQmlEngine;
class QQuickView;
class QScreen;
class QWindow;

namespace lyne {

class ScreenManager;
struct ScreenInfo;

// Pilote une fenêtre de sortie (Assemblée, Retour scène ou écran de test) :
// ouverture sur l'écran choisi, fermeture, retrait quand l'écran disparaît
// et rétablissement à son retour. Le contenu affiché vient de LiveSession et
// MediaEngine ; il n'est jamais modifié par la perte d'un écran.
class OutputController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString role READ role CONSTANT)
    Q_PROPERTY(QString label READ label CONSTANT)
    Q_PROPERTY(bool active READ isActive NOTIFY stateChanged)
    Q_PROPERTY(bool showing READ isShowing NOTIFY stateChanged)
    Q_PROPERTY(QString state READ stateKey NOTIFY stateChanged)
    Q_PROPERTY(bool targetLost READ isTargetLost NOTIFY stateChanged)
    Q_PROPERTY(QString targetScreenId READ targetScreenId NOTIFY stateChanged)
    Q_PROPERTY(QString targetScreenName READ targetScreenName NOTIFY stateChanged)
    Q_PROPERTY(QString mode READ modeKey NOTIFY stateChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY stateChanged)
    Q_PROPERTY(bool coversControlScreen READ coversControlScreen NOTIFY stateChanged)
    // L'image réellement rendue par cette sortie, pour le cadre de la régie.
    Q_PROPERTY(lyne::OutputTap *tap READ tap CONSTANT)

public:
    enum class Mode {
        Windowed,          // fenêtre ordinaire, pour essayer sur un seul écran
        Borderless,        // fenêtre sans bordure aux dimensions de l'écran
        NativeFullscreen,  // plein écran géré par le système (QWindow::showFullScreen)
    };

    // `role` : clé du rôle (« audience », « stage », « test ») ; `viewName` :
    // composant QML affiché dans la fenêtre ; `label` : nom lisible de la sortie.
    OutputController(QQmlEngine *engine, ScreenManager *screens, const QString &role, const QString &viewName,
                     const QString &label, QObject *parent = nullptr);
    ~OutputController() override;

    // Fenêtre de régie : sert à savoir si la sortie va recouvrir l'écran de
    // l'opérateur (cas d'un poste à un seul écran).
    void setControlWindow(QWindow *window);

    Q_INVOKABLE bool open(const QString &screenId, const QString &modeKey);
    Q_INVOKABLE void close();
    Q_INVOKABLE void identifyScreens();
    Q_INVOKABLE bool wouldCoverControlScreen(const QString &screenId, const QString &modeKey) const;

    QString role() const { return m_role; }
    QString label() const { return m_label; }
    // « active » : l'opérateur a demandé la sortie et son écran est présent. Ce n'est pas encore une image à l'écran.
    bool isActive() const { return m_routing.state() == OutputRouting::State::Active; }
    // « showing » : le moteur l'a confirmé — la fenêtre a présenté une première image sur l'écran demandé et,
    // en plein écran, son placement a été contrôlé. C'est le seul état qui autorise « EN DIRECT ».
    bool isShowing() const { return isActive() && m_view && m_frameShown && m_placementOk; }
    // closed | opening | showing | lost
    QString stateKey() const;
    bool isTargetLost() const { return m_routing.state() == OutputRouting::State::TargetLost; }
    QString targetScreenId() const { return m_routing.targetId(); }
    QString targetScreenName() const { return m_targetName; }
    QString modeKey() const { return keyOf(m_mode); }
    QString statusText() const;
    QString lastError() const { return m_lastError; }
    bool coversControlScreen() const { return m_coversControl; }

    QQuickView *view() const;
    OutputTap *tap() const { return m_tap; }

    static QString keyOf(Mode mode);
    static bool modeFromKey(const QString &key, Mode *mode);

signals:
    void stateChanged();
    void targetLostWarning(const QString &screenName);
    void targetRestored(const QString &screenName);
    // La sortie a été refermée parce que le système l'avait placée ailleurs
    // que sur l'écran demandé.
    void placementRefused(const QString &screenName);

private:
    void onScreenConnected(const lyne::ScreenInfo &info);
    void onScreenDisconnected(const lyne::ScreenInfo &info);
    void onScreenGeometryChanged(const QString &id);
    bool showOnTarget();
    void destroyView();
    void schedulePlacementCheck();
    void verifyPlacement();
    QString modeLabel() const;

    QQmlEngine *m_engine = nullptr;
    ScreenManager *m_screens = nullptr;
    QPointer<QWindow> m_controlWindow;
    QPointer<QQuickView> m_view;
    OutputTap *m_tap = nullptr;
    QList<QPointer<QQuickView>> m_identifyOverlays;
    OutputRouting m_routing;
    QString m_role;
    QString m_viewName;
    QString m_label;
    Mode m_mode = Mode::Windowed;
    QString m_targetName;
    QString m_lastError;
    quint64 m_placementGeneration = 0;
    quint64 m_viewGeneration = 0;
    QMetaObject::Connection m_frameConnection;
    bool m_frameShown = false;    // la fenêtre a présenté sa première image
    bool m_placementOk = false;   // elle est bien sur l'écran demandé (immédiat en fenêtre de test)
    bool m_placementRetried = false;
    bool m_coversControl = false;
};

} // namespace lyne
