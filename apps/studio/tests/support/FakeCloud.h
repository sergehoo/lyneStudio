#pragma once

// Faux serveur Lyne Admin, en mémoire, pour les essais du moteur de
// synchronisation. Il reproduit les règles de l'API réelle qui comptent
// pour le poste : révisions immuables, base de révision, opérations
// idempotentes, conflit sans écrasement, fil des changements par curseur,
// empreinte recalculée, poste révoqué. Les vrais échanges HTTP et la
// signature sont essayés ailleurs (tst_cloud_http, puis contre la vraie API).

#include "cloud/CloudBackend.h"
#include "core/CanonicalJson.h"

#include <QCryptographicHash>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QSet>
#include <QTimer>

namespace lyne::testing {

struct FakeRevision {
    int number = 0;
    QJsonObject manifest;
    QString checksum;
    QString title;
    QString author;   // identifiant du poste, ou « admin »
};

class FakeCloudServer
{
public:
    QString organizationId = QStringLiteral("11111111-1111-4111-8111-111111111111");
    QString organizationName = QStringLiteral("Assemblée d'essai");
    QString email = QStringLiteral("regie@exemple.org");
    QString password = QStringLiteral("mot-de-passe-d-essai");
    bool canEnroll = true;

    QHash<QString, QList<FakeRevision>> shows;
    struct Change {
        qint64 seq = 0;
        QString showId;
        int revision = 0;
    };
    QList<Change> changes;
    struct KnownOperation {
        OperationResult result;
        QString installation;
        QString checksum;
        int baseRevision = 0;
    };
    QHash<QString, KnownOperation> operations;
    struct StoredAsset {
        RemoteAsset info;
        QByteArray content;
        bool ready = false;
        QString depositedBy;
    };
    QHash<QString, StoredAsset> assets;         // médias déposés, par identifiant
    QSet<QString> foreignAssets;                // identifiants pris par une autre organisation
    qint64 assetMaxBytes = 0;                   // 0 : pas de limite
    QHash<QString, QByteArray> installations;   // identifiant → clé publique
    QSet<QString> revoked;
    QSet<QString> foreignShows;                  // identifiants pris par une autre organisation
    int nextInstallation = 1;

    int revisionCount(const QString &showId) const { return int(shows.value(showId).size()); }
    FakeRevision current(const QString &showId) const { return shows.value(showId).isEmpty() ? FakeRevision() : shows.value(showId).constLast(); }

    // Publication venue d'ailleurs (autre poste, Lyne Admin) : renvoie le numéro de révision.
    int publishFromElsewhere(const QString &showId, const QJsonObject &manifest, const QString &title = QStringLiteral("Culte"))
    {
        return append(showId, manifest, title, QStringLiteral("ailleurs")).number;
    }

    FakeRevision append(const QString &showId, const QJsonObject &manifest, const QString &title, const QString &author)
    {
        FakeRevision revision;
        revision.number = revisionCount(showId) + 1;
        revision.manifest = manifest;
        revision.checksum = CanonicalJson::checksum(manifest);
        revision.title = title;
        revision.author = author;
        shows[showId].append(revision);
        changes.append({ changes.size() + 1, showId, revision.number });
        return revision;
    }

    OperationResult apply(const QString &installation, const SyncOperation &operation)
    {
        OperationResult answer;
        answer.operationId = operation.operationId;
        const auto known = operations.constFind(operation.operationId);
        if (known != operations.constEnd()) {
            if (known->installation != installation || known->checksum != operation.checksum || known->baseRevision != operation.baseRevision) {
                answer.result = QStringLiteral("rejected");
                answer.code = QStringLiteral("operation_id_reused");
                return answer;
            }
            answer = known->result;
            answer.originalResult = known->result.result;
            answer.result = QStringLiteral("duplicate");
            if (answer.originalResult == QLatin1String("conflict")) {
                answer.currentRevision = revisionCount(operation.serviceId);
                answer.currentChecksum = current(operation.serviceId).checksum;
            }
            return answer;
        }

        const QJsonObject manifest = QJsonDocument::fromJson(operation.manifest).object();
        const int now = revisionCount(operation.serviceId);
        if (CanonicalJson::checksum(manifest) != operation.checksum) {
            answer.result = QStringLiteral("rejected");
            answer.code = QStringLiteral("checksum_mismatch");
        } else if (foreignShows.contains(operation.serviceId)) {
            answer.result = QStringLiteral("rejected");
            answer.code = QStringLiteral("identifier_unavailable");
            answer.detail = QStringLiteral("Cet identifiant ne peut pas être utilisé.");
        } else if (operation.action == QLatin1String("create") && operation.baseRevision != 0) {
            answer.result = QStringLiteral("rejected");
            answer.code = QStringLiteral("bad_base_revision");
        } else if (operation.action == QLatin1String("revise") && now == 0) {
            answer.result = QStringLiteral("rejected");
            answer.code = QStringLiteral("not_found");
            answer.detail = QStringLiteral("Ce service n'existe pas dans cette organisation.");
        } else if (operation.baseRevision != now) {
            answer.result = QStringLiteral("conflict");
            answer.currentRevision = now;
            answer.currentChecksum = current(operation.serviceId).checksum;
        } else {
            const FakeRevision revision = append(operation.serviceId, manifest, operation.title, installation);
            answer.result = QStringLiteral("applied");
            answer.revision = revision.number;
            answer.checksum = revision.checksum;
        }
        operations.insert(operation.operationId, { answer, installation, operation.checksum, operation.baseRevision });
        return answer;
    }
};

class FakeCloudBackend : public CloudBackend
{
public:
    explicit FakeCloudBackend(FakeCloudServer *server, QObject *parent = nullptr)
        : CloudBackend(parent)
        , m_server(server)
    {
    }

    // Pannes simulées.
    bool online = true;                 // false : serveur injoignable
    bool loseNextPushAnswer = false;    // le serveur applique, mais sa réponse n'arrive jamais
    CloudError forcedError;             // réponse d'erreur imposée aux requêtes signées
    bool hold = false;                  // garde les réponses jusqu'à release()

    bool truncateNextDownload = false;  // le fichier arrive incomplet
    bool loseNextUpload = false;        // l'envoi du fichier échoue en route

    // Ce que le poste a réellement envoyé.
    bool damageNextUpload = false;
    QStringList calls;                  // dans l'ordre : « announce:id », « upload:id », « push », « download:id »…
    int announceCalls = 0;
    int uploadCalls = 0;
    int downloadCalls = 0;
    int assetInfoCalls = 0;
    int signInCalls = 0;
    int pushCalls = 0;
    int fetchCalls = 0;
    QList<QList<SyncOperation>> pushed;
    QStringList seenPasswords;

    void release()
    {
        hold = false;
        const auto waiting = m_held;
        m_held.clear();
        for (const auto &answer : waiting)
            QTimer::singleShot(0, this, answer);
    }

    void signIn(const QString &serverUrl, const QString &email, const QString &password, SignInCallback done) override
    {
        ++signInCalls;
        seenPasswords << password;
        m_signedIn = false;
        deliver([this, serverUrl, email, password, done] {
            if (!online)
                return done(offline(), {});
            if (email != m_server->email || password != m_server->password)
                return done({ QStringLiteral("invalid_credentials"), 401, QStringLiteral("Adresse e-mail ou mot de passe incorrect.") }, {});
            m_signedIn = true;
            CloudOrganization organization;
            organization.id = m_server->organizationId;
            organization.name = m_server->organizationName;
            organization.role = m_server->canEnroll ? QStringLiteral("owner") : QStringLiteral("editor");
            organization.canEnroll = m_server->canEnroll;
            done({}, { organization });
        });
    }

    void enroll(const QString &organizationId, const QString &name, const QByteArray &publicKey, EnrollCallback done) override
    {
        Q_UNUSED(name);
        deliver([this, organizationId, publicKey, done] {
            if (!online)
                return done(offline(), {});
            if (!m_signedIn || organizationId != m_server->organizationId)
                return done({ QStringLiteral("not_found"), 404, QStringLiteral("Ressource introuvable.") }, {});
            if (!m_server->canEnroll)
                return done({ QStringLiteral("permission_denied"), 403, QStringLiteral("Permission insuffisante.") }, {});
            if (m_server->installations.values().contains(publicKey))
                return done({ QStringLiteral("already_enrolled"), 409, QStringLiteral("Cette clé est déjà inscrite.") }, {});
            const QString id = QStringLiteral("poste-%1").arg(m_server->nextInstallation++);
            m_server->installations.insert(id, publicKey);
            done({}, id);
        });
    }

    void signOut(DoneCallback done) override
    {
        m_signedIn = false;
        ++signOutCalls;
        deliver([done] { done({}); });
    }
    int signOutCalls = 0;

    void fetchChanges(const SyncLink &link, qint64 cursor, int limit, ChangesCallback done) override
    {
        ++fetchCalls;
        deliver([this, link, cursor, limit, done] {
            ChangesPage page;
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal, page);
            page.nextCursor = cursor;
            for (const FakeCloudServer::Change &entry : std::as_const(m_server->changes)) {
                if (entry.seq <= cursor)
                    continue;
                if (page.changes.size() >= limit) {
                    page.hasMore = true;
                    break;
                }
                const FakeRevision revision = m_server->shows.value(entry.showId).at(entry.revision - 1);
                RemoteChange change;
                change.seq = entry.seq;
                change.resource = QStringLiteral("show");
                change.resourceId = entry.showId;
                change.revision = entry.revision;
                change.change = entry.revision == 1 ? QStringLiteral("created") : QStringLiteral("revised");
                change.title = revision.title;
                change.checksum = revision.checksum;
                change.manifest = revision.manifest;
                change.hasManifest = true;
                page.changes.append(change);
                page.nextCursor = entry.seq;
            }
            done({}, page);
        });
    }

    void pushOperations(const SyncLink &link, const QList<SyncOperation> &operations, OperationsCallback done) override
    {
        ++pushCalls;
        calls << QStringLiteral("push");
        pushed.append(operations);
        deliver([this, link, operations, done] {
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal, {});
            QList<OperationResult> results;
            for (const SyncOperation &operation : operations)
                results.append(m_server->apply(link.installationId, operation));
            if (loseNextPushAnswer) {
                loseNextPushAnswer = false;
                return done(offline(), {});   // appliqué côté serveur, mais le poste n'en sait rien
            }
            done({}, results);
        });
    }

    // --- Médias ----------------------------------------------------------------------------------

    void announceAsset(const SyncLink &link, const RemoteAsset &asset, AnnounceCallback done) override
    {
        ++announceCalls;
        calls << QStringLiteral("announce:") + asset.id;
        deliver([this, link, asset, done] {
            AssetAnnouncement answer;
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal, answer);
            if (m_server->assetMaxBytes > 0 && asset.size > m_server->assetMaxBytes)
                return done({ QStringLiteral("asset_too_large"), 413, QStringLiteral("La taille maximale est dépassée.") }, answer);
            if (m_server->foreignAssets.contains(asset.id))
                return done({ QStringLiteral("identifier_unavailable"), 409, QStringLiteral("Cet identifiant ne peut pas être utilisé.") }, answer);
            const auto known = m_server->assets.constFind(asset.id);
            if (known != m_server->assets.constEnd() && known->ready) {
                if (known->info.sha256 != asset.sha256 || known->info.size != asset.size) {
                    return done({ QStringLiteral("asset_content_differs"), 409,
                                  QStringLiteral("Ce média est déjà disponible avec un autre contenu : un média publié ne change plus.") }, answer);
                }
                answer.present = true;
                return done({}, answer);
            }
            m_server->assets.insert(asset.id, { asset, {}, false, link.installationId });
            answer.uploadUrl = QStringLiteral("https://admin.exemple.org/api/v1/uploads/%1?signature=essai").arg(asset.id);
            answer.uploadMethod = QStringLiteral("PUT");
            done({}, answer);
        });
    }

    void uploadAsset(const SyncLink &link, const AssetAnnouncement &where, const QString &filePath, const QString &mime, DoneCallback done) override
    {
        Q_UNUSED(mime);
        ++uploadCalls;
        calls << QStringLiteral("upload:") + where.uploadUrl.section(QLatin1Char('/'), -1).section(QLatin1Char('?'), 0, 0);
        deliver([this, link, where, filePath, done] {
            if (!online)
                return done(offline());
            if (loseNextUpload) {
                loseNextUpload = false;
                return done(offline());
            }
            const QString id = where.uploadUrl.section(QLatin1Char('/'), -1).section(QLatin1Char('?'), 0, 0);
            QFile file(filePath);
            if (!m_server->assets.contains(id) || !file.open(QIODevice::ReadOnly))
                return done({ QStringLiteral("upload_url_invalid"), 403, QStringLiteral("Adresse de téléversement invalide.") });
            m_server->assets[id].content = file.readAll();
            Q_UNUSED(link);
            done({});
        });
    }

    void completeAsset(const SyncLink &link, const QString &assetId, DoneCallback done) override
    {
        deliver([this, link, assetId, done] {
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal);
            auto asset = m_server->assets.find(assetId);
            if (asset == m_server->assets.end())
                return done({ QStringLiteral("not_found"), 404, QStringLiteral("Ce média n'existe pas dans cette organisation.") });
            if (damageNextUpload) {
                damageNextUpload = false;       // le contenu est arrivé abîmé : le serveur ne le garde pas
                asset->content.chop(1);
            }
            const QString sha = QString::fromLatin1(QCryptographicHash::hash(asset->content, QCryptographicHash::Sha256).toHex());
            if (asset->content.size() != asset->info.size || sha != asset->info.sha256) {
                asset->content.clear();
                return done({ QStringLiteral("checksum_mismatch"), 422, QStringLiteral("La taille ou l'empreinte du contenu reçu ne correspond pas.") });
            }
            asset->ready = true;
            done({});
        });
    }

    void fetchAssetInfo(const SyncLink &link, const QString &assetId, AssetCallback done) override
    {
        ++assetInfoCalls;
        deliver([this, link, assetId, done] {
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal, {});
            const auto asset = m_server->assets.constFind(assetId);
            if (asset == m_server->assets.constEnd())
                return done({ QStringLiteral("not_found"), 404, QStringLiteral("Ce média n'existe pas dans cette organisation.") }, {});
            if (!asset->ready)
                return done({ QStringLiteral("asset_not_ready"), 409, QStringLiteral("Ce média a été annoncé mais son contenu n'est pas encore arrivé.") }, {});
            done({}, asset->info);
        });
    }

    void downloadAsset(const SyncLink &link, const QString &assetId, const QString &targetPath, qint64 expectedSize,
                       DownloadCallback done) override
    {
        ++downloadCalls;
        calls << QStringLiteral("download:") + assetId;
        deliver([this, link, assetId, targetPath, expectedSize, done] {
            const CloudError refusal = refusalFor(link);
            if (!refusal.ok())
                return done(refusal, 0, {});
            const auto asset = m_server->assets.constFind(assetId);
            if (asset == m_server->assets.constEnd() || !asset->ready)
                return done({ QStringLiteral("not_found"), 404, QStringLiteral("Ce média n'existe pas dans cette organisation.") }, 0, {});
            QByteArray content = asset->content;
            if (truncateNextDownload) {
                truncateNextDownload = false;
                content.chop(content.size() / 2);
            }
            if (content.size() > expectedSize)   // comme le vrai client : rien n'est gardé au-delà de la taille annoncée
                return done({ QStringLiteral("asset_too_long"), 0, QStringLiteral("Plus de données qu'annoncé (essai).") }, 0, {});
            QFile file(targetPath);
            if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate) || file.write(content) != content.size())
                return done({ QStringLiteral("file_unwritable"), 0, QStringLiteral("Écriture impossible.") }, 0, {});
            file.close();
            done({}, content.size(), QString::fromLatin1(QCryptographicHash::hash(content, QCryptographicHash::Sha256).toHex()));
        });
    }

private:
    static CloudError offline() { return { QStringLiteral("network"), 0, QStringLiteral("Serveur injoignable (essai).") }; }

    CloudError refusalFor(const SyncLink &link) const
    {
        if (!online)
            return offline();
        if (!forcedError.ok())
            return forcedError;
        if (!m_server->installations.contains(link.installationId))
            return { QStringLiteral("installation_not_authenticated"), 401, QStringLiteral("Signature de poste absente ou invalide.") };
        if (m_server->revoked.contains(link.installationId))
            return { QStringLiteral("installation_revoked"), 401, QStringLiteral("Ce poste a été révoqué par son organisation.") };
        if (link.organizationId != m_server->organizationId)
            return { QStringLiteral("not_found"), 404, QStringLiteral("Cette organisation n'existe pas ou ne vous est pas accessible.") };
        return {};
    }

    void deliver(std::function<void()> answer)
    {
        // Toujours plus tard, comme un vrai réseau : jamais dans l'appel lui-même.
        if (hold)
            m_held.append(std::move(answer));
        else
            QTimer::singleShot(0, this, std::move(answer));
    }

    FakeCloudServer *m_server = nullptr;
    bool m_signedIn = false;
    QList<std::function<void()>> m_held;
};

} // namespace lyne::testing
