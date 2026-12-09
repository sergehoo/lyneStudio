#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

class QQuickWindow;

namespace lyne {

class LiveState;
class LocalControlServer;
class MediaCapabilities;
class MediaEngine;
class ObsWebSocketAdapter;
class OutputController;
class ScreenManager;
class SerialPortScanner;

// Autotest de bout en bout lancé par `lyne-studio --selftest <dossier>`.
// Il pilote la vraie application (vraies fenêtres, vrai décodage, vrai
// serveur de contrôle), enregistre des captures et écrit rapport.json.
// C'est l'outil de vérification de la Phase 0 : il dit ce qui a réellement
// fonctionné sur la machine où il tourne, rien de plus.
class SelfTest : public QObject
{
    Q_OBJECT

public:
    struct Options {
        QString outputDir;
        QString screenFilter;       // sous-chaîne du nom de l'écran cible (défaut : principal)
        QStringList playableMedia;  // fichiers censés être lisibles
        QStringList rejectedMedia;  // fichiers censés être refusés proprement
        bool fullscreen = false;    // essaie les deux modes plein écran sur la cible
        int hotplugSeconds = 0;     // attend un débranchement puis un retour de la cible
        int obsPort = 0;            // teste la connexion OBS sur 127.0.0.1:<port>
        QString obsPassword;
    };

    struct Context {
        QQuickWindow *mainWindow = nullptr;
        ScreenManager *screens = nullptr;
        OutputController *output = nullptr;
        LiveState *live = nullptr;
        MediaEngine *media = nullptr;
        MediaCapabilities *capabilities = nullptr;
        SerialPortScanner *serialPorts = nullptr;
        LocalControlServer *control = nullptr;
        ObsWebSocketAdapter *obs = nullptr;
    };

    SelfTest(const Context &context, const Options &options, QObject *parent = nullptr);

    // Exécute tous les essais puis quitte l'application (code 0 si tout passe).
    void run();

private:
    void record(const QString &name, bool ok, const QJsonObject &details = {});
    QString targetScreenId() const;
    bool grab(QQuickWindow *window, const QString &fileName, QJsonObject *details);
    bool openOutput(const QString &mode, QJsonObject *details);
    void showTab(int index);

    void stepEnvironment();
    void stepMainWindow();
    void stepOutputModeList();
    void stepWindowedOutput();
    void stepNavigation();
    void stepBlackAndSafety();
    void stepPattern();
    void stepMedia();
    void stepMissingMedia();
    void stepControlServer();
    void stepSerialPorts();
    void stepObs();
    void stepFullscreen();
    void stepMisplacedOutput();
    void stepHotplug();

    Context m_ctx;
    Options m_options;
    QJsonArray m_steps;
    int m_failures = 0;
};

} // namespace lyne
