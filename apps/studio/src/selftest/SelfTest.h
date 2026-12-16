#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

class QQuickItem;
class QQuickWindow;

namespace lyne {

class SourcePool;
class BroadcastHub;

class AirStatus;
class CloudSync;
class DisplayAwake;
class Library;
class LiveSession;
class LocalControlServer;
class MediaCapabilities;
class MediaEngine;
class MotionGuard;
class ObsWebSocketAdapter;
class OutputController;
class PresentationImporter;
class SequencePlayer;
class ScreenConfig;
class ScreenManager;
class SerialPortScanner;
class ServiceDocument;
class ShortcutSettings;
class StageDisplay;
class StudioController;

// Autotest de bout en bout lancé par `lyne-studio --selftest <dossier>`.
// Il pilote la vraie application (vraie base SQLite, vraies fenêtres, vrai
// décodage, vrai serveur de contrôle) dans une bibliothèque temporaire,
// enregistre des captures et écrit rapport.json. Il dit ce qui a réellement
// fonctionné sur la machine où il tourne, rien de plus.
//
// Phases :
//   all     — tout le scénario dans un seul processus ;
//   prepare — crée le service, passe à l'antenne, puis quitte ;
//   reopen  — nouveau processus sur la même bibliothèque : le service doit
//             revenir à l'identique et la reprise être proposée ;
//   cloud   — seulement Lyne Admin, contre une API d'essai (tools/sync-e2e.sh) ;
//   interface — les parcours de la régie menés par de vrais clics de souris et de
//             vraies frappes dans la fenêtre, avec un relevé des libellés coupés
//             et des commandes grisées qui ne s'expliqueraient pas.
class SelfTest : public QObject
{
    Q_OBJECT

public:
    struct Options {
        QString outputDir;
        QString phase = QStringLiteral("all");
        QString screenFilter;       // écran de l'Assemblée (défaut : principal)
        QString stageScreenFilter;  // écran du retour scène (défaut : aucun)
        QString samplesDir;         // dossier « samples » du dépôt
        int hotplugSeconds = 0;
        int obsPort = 0;
        QString obsPassword;
        QString apiUrl;             // API Lyne Admin d'essai (facultative)
        QString apiEmail;           // son compte ; le mot de passe vient de LYNE_E2E_PASSWORD
    };

    struct Context {
        QQuickWindow *mainWindow = nullptr;
        Library *library = nullptr;
        ServiceDocument *document = nullptr;
        LiveSession *live = nullptr;
        StudioController *studio = nullptr;
        ScreenManager *screens = nullptr;
        ScreenConfig *screenConfig = nullptr;
        OutputController *audienceOutput = nullptr;
        OutputController *stageOutput = nullptr;
        StageDisplay *stageDisplay = nullptr;
        ShortcutSettings *shortcuts = nullptr;
        MediaEngine *media = nullptr;
        MediaCapabilities *capabilities = nullptr;
        SerialPortScanner *serialPorts = nullptr;
        LocalControlServer *control = nullptr;
        ObsWebSocketAdapter *obs = nullptr;
        CloudSync *cloud = nullptr;
        DisplayAwake *displayAwake = nullptr;
        MotionGuard *motion = nullptr;
        AirStatus *air = nullptr;
        MediaEngine *preview = nullptr;   // lecteur d'aperçu de la bibliothèque
        PresentationImporter *presentations = nullptr;
        SequencePlayer *programSequence = nullptr;
        SequencePlayer *previewSequence = nullptr;
        SourcePool *sources = nullptr;     // incrustations (PiP)
        BroadcastHub *broadcast = nullptr; // téléphones Lyne Broadcast
    };

    SelfTest(const Context &context, const Options &options, QObject *parent = nullptr);

    // Exécute le scénario puis quitte l'application (code 0 si tout passe).
    void run();

protected:
    // Pendant la phase « interface », la souris et le clavier réels sont tenus à l'écart de la fenêtre
    // d'essai : seuls comptent les clics et les frappes du parcours.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void record(const QString &name, bool ok, const QJsonObject &details = {});
    // Essai qui n'a pas pu être mené sur ce poste : noté à part, jamais compté comme réussi.
    void skip(const QString &name, const QString &reason);
    void finish();
    // Capture une fenêtre ; l'enregistre si `fileName` n'est pas vide.
    QImage capture(QQuickWindow *window, const QString &fileName, QJsonObject *details);
    // Écart moyen entre deux images ramenées à la même petite taille (0 : identiques).
    static double imageDifference(const QImage &a, const QImage &b);
    QQuickWindow *audienceWindow() const;
    QString sample(const QString &relativePath) const;
    QString screenIdMatching(const QString &filter) const;
    void showLibraryTab(int index);
    bool importMedia(const QString &path, bool copy, QString *mediaId, QString *message);
    int itemIndexOfKind(const QString &kind, int occurrence = 0) const;

    void stepEnvironment();
    void stepEmptyWindow();
    void stepBuildService();
    void stepCloseAndReopenInProcess();
    void stepScreenConfiguration();
    void stepPreviewAndLive();
    void stepVerifyAfterClose();
    void stepSequenceOnOutput();
    void stepEveryKindLive();
    void stepAnnouncementsLayer();
    void stepOutputResolutions();
    void stepDisplayAwake();
    void stepBlackAndSafety();
    void stepStageDisplay();
    void stepVideo();
    void stepMeasuredLoad();
    void stepThemeLayout();
    void stepPinnedBackground();
    void stepTicker();
    void stepBand();
    void stepPip();
    void stepCamera();
    void stepPhone();
    void stepOutputFrame();
    void stepEditorMatchesOutput();
    void stepMediaOnOutput();
    void stepAnimatedTitle();
    void stepMissingMedia();
    void stepUnsupportedMedia();
    void stepRehearsal();
    void stepUndo();
    void stepInspectorAndThemes();
    void stepShortcuts();
    void stepShowPackage();
    void stepControlServer();
    void stepRemotePage();
    void stepCloud();
    void stepObs();
    void stepHotplug();
    void stepPrepareForRestart();
    void stepVerifyAfterRestart();

    // --- Phase « interface » : la régie pilotée comme par un opérateur ------------------
    void stepInterface();
    QQuickItem *uiItem(const QString &objectName) const;
    // Bouton visible portant ce libellé, cherché dans la zone nommée (ou dans toute la fenêtre).
    QQuickItem *uiButton(const QString &text, const QString &withinObjectName = {}) const;
    QQuickItem *uiDelegate(const QString &listObjectName, int index) const;
    // La n-ième ligne visible d'une liste, de haut en bas (pour les listes dont les lignes n'ont pas de rang).
    QQuickItem *uiListItem(const QString &listObjectName, int position) const;
    bool uiShowsText(const QString &text, const QString &withinObjectName = {}) const;
    // Vrai clic : l'événement passe par la fenêtre, comme celui de la souris.
    bool uiClick(QQuickItem *item, int times = 1);
    void uiHover(QQuickItem *item);
    // Glisser : appui au centre de l'élément, déplacement de (dx, dy) points, relâchement.
    bool uiDrag(QQuickItem *item, double dx, double dy);
    void uiType(const QString &text);
    void uiResize(int width, int height);
    // Relevé de ce que voit l'opérateur : libellés coupés, commandes grisées sans explication.
    QJsonObject uiAudit() const;

    Context m_ctx;
    Options m_options;
    QJsonArray m_steps;
    QJsonArray m_skipped;
    QString m_songId;
    QString m_imageId;
    QString m_videoId;
    QString m_audioId;
    int m_failures = 0;
    bool m_awakeAtRest = false;   // une demande de maintien des écrans était-elle tenue avant tout direct ?
    bool m_serviceBuilt = false;
    quint32 m_selfTestAwake = 0;  // demande propre à l'autotest, tenue pendant tout le scénario
};

} // namespace lyne
