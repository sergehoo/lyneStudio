#pragma once

#include "data/SyncStore.h"

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

#include <functional>

namespace lyne {

// Issue d'un appel à Lyne Admin. `code` vide : succès.
struct CloudError {
    // Code stable du serveur (« installation_revoked », « clock_skew »…) ou, quand
    // le serveur n'a pas répondu : « network », « tls », « insecure_url »,
    // « bad_response », « key_unavailable ».
    QString code;
    int httpStatus = 0;
    QString message;   // à montrer à l'opérateur

    bool ok() const { return code.isEmpty(); }
    // Le serveur n'a pas pu être joint ou a failli : rien n'est perdu, on réessaiera.
    bool isTransient() const
    {
        return code == QLatin1String("network") || code == QLatin1String("server_error") || httpStatus == 429;
    }
};

// Une organisation du compte qui se connecte pour inscrire le poste.
struct CloudOrganization {
    QString id;
    QString name;
    QString role;
    bool canEnroll = false;   // le rôle permet-il d'inscrire un poste ?
};

// Un changement du fil de l'organisation.
struct RemoteChange {
    qint64 seq = 0;
    QString resource;         // show, asset
    QString resourceId;
    int revision = 0;
    QString change;           // created, revised
    QString title;
    QString checksum;         // empreinte calculée par le serveur
    QJsonObject manifest;
    bool hasManifest = false;
};

struct ChangesPage {
    QList<RemoteChange> changes;
    qint64 nextCursor = 0;
    bool hasMore = false;
};

// Réponse du serveur à une opération de la file.
struct OperationResult {
    QString operationId;
    QString result;           // applied, duplicate, conflict, rejected
    QString originalResult;   // pour « duplicate » : l'issue d'origine
    QString code;             // pour « rejected »
    QString detail;
    int revision = 0;         // révision créée (applied)
    QString checksum;
    int currentRevision = 0;  // révision courante du serveur (conflict)
    QString currentChecksum;

    // L'issue qui compte, que l'opération soit présentée pour la première fois ou non.
    QString effective() const { return result == QLatin1String("duplicate") ? originalResult : result; }
};

// Un média tel que le serveur le connaît — ou tel qu'un poste l'annonce.
struct RemoteAsset {
    QString id;               // le même que dans la bibliothèque des postes
    QString name;             // nom de fichier, extension comprise
    QString kind;             // image, video, audio, other
    QString mime;
    qint64 size = 0;
    QString sha256;
    QString source;           // provenance déclarée
    QString license;
    QString rightsStatus;
};

// Réponse du serveur à l'annonce d'un média.
struct AssetAnnouncement {
    bool present = false;     // le serveur a déjà ce contenu : rien à envoyer
    QString uploadUrl;        // sinon, adresse temporaire où déposer le fichier
    QString uploadMethod;
};

// Ce dont le moteur de synchronisation a besoin du serveur. Tout est
// asynchrone : aucun appel ne bloque la régie, et la réponse arrive par le
// rappel, sur le fil de l'interface.
class CloudBackend : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    using SignInCallback = std::function<void(const CloudError &, const QList<CloudOrganization> &)>;
    using EnrollCallback = std::function<void(const CloudError &, const QString &installationId)>;
    using DoneCallback = std::function<void(const CloudError &)>;
    using ChangesCallback = std::function<void(const CloudError &, const ChangesPage &)>;
    using OperationsCallback = std::function<void(const CloudError &, const QList<OperationResult> &)>;
    using AnnounceCallback = std::function<void(const CloudError &, const AssetAnnouncement &)>;
    using AssetCallback = std::function<void(const CloudError &, const RemoteAsset &)>;
    using DownloadCallback = std::function<void(const CloudError &, qint64 bytes, const QString &sha256)>;

    // --- Inscription : session d'un membre, le temps d'inscrire le poste ----------------
    // Le mot de passe n'est ni conservé ni journalisé.
    virtual void signIn(const QString &serverUrl, const QString &email, const QString &password, SignInCallback done) = 0;
    virtual void enroll(const QString &organizationId, const QString &name, const QByteArray &publicKey, EnrollCallback done) = 0;
    virtual void signOut(DoneCallback done) = 0;

    // --- Synchronisation : requêtes signées par la clé du poste --------------------------
    virtual void fetchChanges(const SyncLink &link, qint64 cursor, int limit, ChangesCallback done) = 0;
    virtual void pushOperations(const SyncLink &link, const QList<SyncOperation> &operations, OperationsCallback done) = 0;

    // --- Médias : dépôt par le poste qui publie, reprise par les autres ------------------
    virtual void announceAsset(const SyncLink &link, const RemoteAsset &asset, AnnounceCallback done) = 0;
    // Envoie le fichier en flux à l'adresse donnée par l'annonce.
    virtual void uploadAsset(const SyncLink &link, const AssetAnnouncement &where, const QString &filePath, const QString &mime, DoneCallback done) = 0;
    virtual void completeAsset(const SyncLink &link, const QString &assetId, DoneCallback done) = 0;
    virtual void fetchAssetInfo(const SyncLink &link, const QString &assetId, AssetCallback done) = 0;
    // Écrit le contenu dans `targetPath` au fil de la réception et rend la taille et l'empreinte de ce qui a été écrit.
    // La réception est abandonnée dès qu'il arrive plus que `expectedSize` : la place libre a été vérifiée pour
    // cette taille-là, et un serveur fautif ne doit pas pouvoir remplir le disque d'un poste.
    virtual void downloadAsset(const SyncLink &link, const QString &assetId, const QString &targetPath, qint64 expectedSize,
                               DownloadCallback done) = 0;
};

namespace CloudUrl {

// Racine du serveur telle qu'elle sera utilisée : « https://hôte[:port][/préfixe] ».
// Refuse tout ce qui n'est pas HTTPS, sauf vers ce poste même (boucle
// locale), où rien ne circule sur le réseau. Chaîne vide, et `error`
// renseigné, en cas de refus.
QString normalize(const QString &input, QString *error = nullptr);

bool isLoopback(const QString &host);

} // namespace CloudUrl

} // namespace lyne
