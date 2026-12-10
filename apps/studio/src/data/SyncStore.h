#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>

namespace lyne {

class Database;

// Lien du poste avec une organisation de Lyne Admin. La clé privée n'y
// figure pas : seule l'étiquette sous laquelle le Trousseau la garde.
struct SyncLink {
    QString serverUrl;          // racine du serveur, sans barre finale
    QString organizationId;
    QString organizationName;
    QString installationId;     // identifiant du poste côté serveur
    QString installationName;
    QString keyLabel;
    QString keyFingerprint;
    qint64 cursor = 0;          // dernier changement reçu
    QString status = QStringLiteral("active");  // active, revoked
    QDateTime linkedAt;
    QDateTime lastSyncAt;
    QString lastError;

    bool isValid() const { return !installationId.isEmpty(); }
};

// Où en est un service par rapport au serveur.
struct SyncServiceState {
    QString serviceId;
    int baseRevision = 0;       // révision du serveur dont part le contenu local
    QString baseChecksum;       // son empreinte, donnée par le serveur
    QString localChecksum;      // empreinte du contenu local au dernier alignement
    // synced   : aligné (le contenu a pu changer depuis : voir localChecksum)
    // conflict : le serveur a avancé pendant que le contenu local changeait
    // update   : révision reçue, à appliquer par l'opérateur (service ouvert)
    // rejected : publication refusée par le serveur (voir message)
    // ignored  : supprimé de ce poste ; les révisions du serveur ne le font pas revenir
    QString state = QStringLiteral("synced");
    int remoteRevision = 0;     // révision reçue et pas encore appliquée
    QString remoteChecksum;
    QString remoteTitle;
    QByteArray remoteManifest;  // son contenu, gardé pour que l'opérateur choisisse
    QString message;
    QDateTime updatedAt;

    bool isValid() const { return !serviceId.isEmpty(); }
};

// Où en est un média cité par un service synchronisé.
struct SyncMediaState {
    QString mediaId;
    QString sha256;             // empreinte du fichier local quand elle a été calculée
    qint64 size = 0;
    QDateTime modifiedAt;       // date du fichier à ce moment-là : s'il a changé depuis, l'empreinte est à refaire
    // unknown    : rien de connu
    // uploaded   : déposé sur le serveur par ce poste (ou déjà présent là-bas, identique)
    // downloaded : reçu du serveur et ajouté à la bibliothèque
    // received   : reçu et intègre, en attente du contrôle de lecture (voir pendingPath)
    // absent     : cité par un service, mais pas (encore) sur le serveur
    // differs    : le serveur a un autre contenu sous cet identifiant ; non envoyé
    // refused    : refusé par le serveur ou impossible ici (voir message)
    // unreadable : reçu, mais ce poste ne sait pas le lire ; non ajouté
    QString state = QStringLiteral("unknown");
    QString message;
    QString pendingPath;
    int attempts = 0;
    QDateTime nextAttemptAt;    // pas de nouvel essai avant
    QDateTime updatedAt;

    bool isValid() const { return !mediaId.isEmpty(); }
};

// Publication figée dans la file d'envoi.
struct SyncOperation {
    qint64 seq = 0;
    QString operationId;        // stable d'un envoi à l'autre : rend l'opération idempotente
    QString serviceId;
    QString action;             // create, revise
    int baseRevision = 0;
    QString title;
    QByteArray manifest;        // forme canonique, telle qu'elle a été hachée
    QString checksum;
    QDateTime createdAt;
    int attempts = 0;           // 0 : jamais partie du poste
    QDateTime lastAttemptAt;
    QString lastError;

    bool isValid() const { return !operationId.isEmpty(); }
};

// Accès aux tables de synchronisation de la base locale (schémas 3 et 4).
class SyncStore
{
public:
    explicit SyncStore(Database *database);

    QString lastError() const { return m_lastError; }

    // Plusieurs écritures d'un seul tenant (une page de changements et son curseur).
    bool begin();
    bool commit();
    void rollback();

    // --- Lien ------------------------------------------------------------------------
    SyncLink link() const;
    bool saveLink(const SyncLink &link);
    bool setCursor(qint64 cursor);
    bool setLinkStatus(const QString &status, const QString &error);
    bool noteSync(const QDateTime &when, const QString &error);
    // Délier : oublie le lien, l'état des services et la file. Les services restent sur le poste.
    bool clearAll();

    // --- Services ---------------------------------------------------------------------
    SyncServiceState serviceState(const QString &serviceId) const;
    QList<SyncServiceState> serviceStates() const;
    bool saveServiceState(const SyncServiceState &state);
    bool removeServiceState(const QString &serviceId);

    // --- Médias -----------------------------------------------------------------------
    SyncMediaState mediaState(const QString &mediaId) const;
    QList<SyncMediaState> mediaStates() const;
    bool saveMediaState(const SyncMediaState &state);
    bool removeMediaState(const QString &mediaId);

    // --- File d'envoi -----------------------------------------------------------------
    bool enqueue(SyncOperation &operation);                    // renseigne seq
    QList<SyncOperation> pending() const;                      // dans l'ordre de publication
    SyncOperation pendingFor(const QString &serviceId) const;  // la plus ancienne, s'il y en a
    int pendingCount() const;
    // Remplace le contenu d'une opération qui n'est jamais partie du poste.
    bool replaceUnsent(const QString &operationId, const QString &title, const QByteArray &manifest, const QString &checksum);
    // À appeler AVANT l'envoi : une opération comptée comme partie n'est plus remplaçable.
    bool noteAttempt(const QStringList &operationIds, const QDateTime &when, const QString &error);
    bool noteFailure(const QStringList &operationIds, const QString &error);
    bool removeOperation(const QString &operationId);
    int removeOperationsFor(const QString &serviceId);

private:
    bool fail(const QString &what, const QString &detail) const;

    Database *m_database = nullptr;
    mutable QString m_lastError;
};

} // namespace lyne
