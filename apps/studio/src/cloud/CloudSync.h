#pragma once

#include "cloud/CloudBackend.h"
#include "data/Model.h"
#include "data/SyncStore.h"
#include "media/MediaProbe.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace lyne {

class InstallationKeyStore;
class Library;
class ServiceDocument;

// Synchronisation des services du poste avec Lyne Admin.
//
// Principes :
//  - le poste reste maître de son direct : rien de ce qui vient du serveur ne
//    remplace le service ouvert sans un geste de l'opérateur, et jamais
//    pendant qu'il est à l'antenne ;
//  - tout est asynchrone : serveur lent, absent ou en erreur, la régie
//    continue comme si de rien n'était ;
//  - publier est un geste de l'opérateur ; la publication est figée dans une
//    file locale et y reste jusqu'à la réponse du serveur, même après un
//    redémarrage ; rejouée, elle n'est jamais appliquée deux fois ;
//  - un conflit ne détruit rien : le contenu local reste en place, la
//    révision du serveur est gardée à côté, et l'opérateur choisit ;
//  - les fichiers médias cités par un service voyagent avec lui : déposés
//    avant sa publication, repris après sa réception, vérifiés (taille,
//    empreinte, puis lecture réelle) avant d'entrer dans la bibliothèque.
//    Un média publié ne change plus ; rien n'écrase un fichier du poste.
class CloudSync : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ isAvailable CONSTANT)
    Q_PROPERTY(QString unavailableReason READ unavailableReason CONSTANT)
    Q_PROPERTY(QString keyLocation READ keyLocation CONSTANT)
    Q_PROPERTY(bool linked READ isLinked NOTIFY changed)
    Q_PROPERTY(QString serverUrl READ serverUrl NOTIFY changed)
    Q_PROPERTY(QString organizationName READ organizationName NOTIFY changed)
    Q_PROPERTY(QString installationName READ installationName NOTIFY changed)
    Q_PROPERTY(QString keyFingerprint READ keyFingerprint NOTIFY changed)
    // unlinked, idle, syncing, offline, revoked, error
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(QString chipText READ chipText NOTIFY changed)
    // Ce que le poste est en train de faire pendant une synchronisation (envoi ou réception d'un média…).
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(bool busy READ isBusy NOTIFY changed)
    Q_PROPERTY(int pendingCount READ pendingCount NOTIFY changed)
    Q_PROPERTY(int attentionCount READ attentionCount NOTIFY changed)
    Q_PROPERTY(QString lastSyncText READ lastSyncText NOTIFY changed)
    Q_PROPERTY(QVariantList services READ services NOTIFY changed)
    // Inscription du poste
    Q_PROPERTY(bool signingIn READ isSigningIn NOTIFY changed)
    Q_PROPERTY(bool signedIn READ isSignedIn NOTIFY changed)
    Q_PROPERTY(QVariantList organizations READ organizations NOTIFY changed)
    Q_PROPERTY(QString enrollError READ enrollError NOTIFY changed)

public:
    static constexpr int kManifestMaxBytes = 1024 * 1024;   // limite du serveur pour un service
    static constexpr int kBatchMaxOperations = 50;
    static constexpr int kBatchMaxBytes = 3 * 1024 * 1024;   // sous la limite de 4 Mio du serveur
    static constexpr int kPageSize = 50;
    static constexpr qint64 kFreeSpaceMargin = 256LL * 1024 * 1024;   // gardé libre après la réception d'un média

    CloudSync(Library *library, ServiceDocument *document, CloudBackend *backend, InstallationKeyStore *keys,
              QObject *parent = nullptr);

    // Le service ouvert est-il à l'antenne ? (branché sur la session de direct)
    void setOnAirProbe(std::function<bool()> probe) { m_onAir = std::move(probe); }
    // Contrôle de lecture d'un média reçu, avant son entrée dans la bibliothèque. Par
    // défaut : le test de décodage réel du poste (MediaProbe).
    using MediaVerifier = std::function<void(const QString &path, std::function<void(const MediaProbeResult &)> done)>;
    void setMediaVerifier(MediaVerifier verifier) { m_verify = std::move(verifier); }
    // L'écran est-il en veille ? (le système ne livre alors aucune image vidéo)
    void setDisplayAsleepProbe(std::function<bool()> probe) { m_displayAsleep = std::move(probe); }
    // Cadence des synchronisations automatiques ; 0 : seulement à la demande (essais).
    void setIntervals(int normalMs, int firstRetryMs, int maxRetryMs);
    // À appeler une fois l'application prête : reprend la file laissée à l'arrêt.
    void start();

    bool isAvailable() const;
    QString unavailableReason() const;
    QString keyLocation() const;
    bool isLinked() const { return m_link.isValid(); }
    QString serverUrl() const { return m_link.serverUrl; }
    QString organizationName() const { return m_link.organizationName; }
    QString installationName() const { return m_link.installationName; }
    QString keyFingerprint() const;
    QString status() const;
    QString statusText() const;
    QString chipText() const;
    QString activity() const { return m_activity; }
    bool isBusy() const { return m_busy; }
    int pendingCount() const;
    int attentionCount() const;
    QString lastSyncText() const;
    QVariantList services() const;
    bool isSigningIn() const { return m_signingIn; }
    bool isSignedIn() const { return m_signedIn; }
    QVariantList organizations() const { return m_organizations; }
    QString enrollError() const { return m_enrollError; }

    const SyncLink &link() const { return m_link; }
    SyncStore &store() { return m_store; }
    // État d'un service tel que l'opérateur le voit :
    // local, synced, modified, queued, conflict, update, rejected.
    QString serviceStateOf(const QString &serviceId) const;

    // Ce que le poste envoie pour un service : son contenu, sans l'état du
    // direct (« en préparation », « en direct »), qui est propre à chaque poste.
    static QJsonObject manifestOf(const Service &service);
    // Médias cités par le contenu d'un service (fonds, images, vidéos, éléments média).
    static QStringList mediaOf(const Service &service);
    // Nom de fichier sûr pour ranger un média reçu : jamais de chemin, jamais de caractère piégé.
    static QString safeFileName(const QString &name);

    // --- Inscription ---------------------------------------------------------------
    // Le mot de passe sert à ouvrir une session le temps d'inscrire le poste ;
    // il n'est ni gardé ni journalisé.
    Q_INVOKABLE void signIn(const QString &serverUrl, const QString &email, const QString &password);
    Q_INVOKABLE void enroll(const QString &organizationId, const QString &stationName);
    Q_INVOKABLE void cancelSignIn();
    // Oublie le lien et détruit la clé du poste. Les services restent sur le poste.
    Q_INVOKABLE QVariantMap unlink();

    // --- Synchronisation -----------------------------------------------------------
    // Toutes renvoient { ok, message }.
    Q_INVOKABLE QVariantMap publish(const QString &serviceId);
    Q_INVOKABLE void syncNow();
    // Conflit : publier ma version par-dessus la révision du serveur…
    Q_INVOKABLE QVariantMap keepMine(const QString &serviceId);
    // … ou prendre celle du serveur ; la mienne est d'abord gardée en copie.
    Q_INVOKABLE QVariantMap takeTheirs(const QString &serviceId);
    // Mise à jour reçue pour le service ouvert : l'appliquer.
    Q_INVOKABLE QVariantMap applyUpdate(const QString &serviceId);
    // Publication refusée : en prendre acte.
    Q_INVOKABLE QVariantMap dismissRejection(const QString &serviceId);

signals:
    void changed();
    // level : "info", "warning" ou "error".
    void notice(const QString &level, const QString &text);
    // Fin d'un cycle (envoi puis réception), réussi ou non.
    void cycleFinished(bool ok);

private:
    QVariantMap result(bool ok, const QString &message) const;
    QString checksumOf(const Service &service) const;
    QString stateFor(const SyncServiceState &state, bool pending, const QString &localChecksum) const;
    void reconcileDeletedServices();
    void refresh();
    void schedule(int delayMs);

    struct Cached {
        int revision = -1;
        QString checksum;
        QStringList media;
    };
    Cached cached(const ServiceSummary &summary) const;
    QString mediaNoteFor(const QStringList &mediaIds, bool published, bool *warning) const;

    void beginCycle();
    // Médias : dépôt avant la publication des services…
    void prepareMedia();
    void uploadNext();
    void onMediaHashed(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256);
    void markUploaded(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256);
    bool mediaRefused(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256, const CloudError &error);
    // … reprise après la réception des services.
    void fetchMedia();
    void downloadNext();
    void verifyReceived(const RemoteAsset &info, const QString &path);
    void postponeMedia(const QString &mediaId, const QString &message);
    // Supprime le fichier d'un média reçu qui attendait son contrôle de lecture (jamais un fichier de la bibliothèque).
    void discardPending(const SyncMediaState &media);
    bool endsCycle(const CloudError &error) const;
    void flush();
    void handleResult(const SyncOperation &operation, const OperationResult &result);
    void pull();
    bool applyChange(const RemoteChange &change);
    void finishCycle(const CloudError &error);
    bool replaceLocal(const Service &local, const SyncServiceState &state, QString *error);
    void queueOperation(const Service &service, const SyncServiceState &state, int baseRevision);

    Library *m_library = nullptr;
    ServiceDocument *m_document = nullptr;
    CloudBackend *m_backend = nullptr;
    InstallationKeyStore *m_keys = nullptr;
    SyncStore m_store;
    SyncLink m_link;
    std::function<bool()> m_onAir;

    QTimer m_timer;
    int m_normalMs = 60000;
    int m_firstRetryMs = 15000;
    int m_maxRetryMs = 300000;
    int m_retryMs = 0;
    bool m_started = false;
    bool m_busy = false;
    bool m_again = false;
    QString m_cycleError;       // dernier échec, à montrer
    QString m_cycleErrorCode;
    QSet<QString> m_republish;  // à republier dès la réponse de l'envoi en cours
    int m_received = 0;
    int m_updated = 0;

    bool m_signingIn = false;
    bool m_signedIn = false;
    QString m_signInServer;
    QVariantList m_organizations;
    QString m_enrollError;

    MediaVerifier m_verify;
    std::function<bool()> m_displayAsleep;
    QString m_activity;
    QStringList m_uploadQueue;
    QStringList m_downloadQueue;
    int m_mediaSent = 0;
    int m_mediaReceived = 0;

    mutable QHash<QString, Cached> m_cache;  // service → empreinte et médias cités, pour sa révision locale
};

} // namespace lyne
