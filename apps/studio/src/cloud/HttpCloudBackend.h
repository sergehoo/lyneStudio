#pragma once

#include "cloud/CloudBackend.h"

#include <QUrl>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

namespace lyne {

class InstallationKeyStore;

// Appels réels à l'API Lyne Admin (HTTPS).
//
//  - Inscription : session par cookie d'un membre, dans un gestionnaire
//    réseau à part, détruit à la déconnexion avec ses cookies.
//  - Synchronisation : aucune session ni cookie ; chaque requête est signée
//    par la clé du poste (voir services/api/core/installation_auth.py).
//
// Aucune redirection n'est suivie et aucune erreur de certificat n'est
// ignorée.
class HttpCloudBackend final : public CloudBackend
{
    Q_OBJECT

public:
    explicit HttpCloudBackend(InstallationKeyStore *keys, QObject *parent = nullptr);
    ~HttpCloudBackend() override;

    void setTimeoutMs(int milliseconds) { m_timeoutMs = milliseconds; }

    void signIn(const QString &serverUrl, const QString &email, const QString &password, SignInCallback done) override;
    void enroll(const QString &organizationId, const QString &name, const QByteArray &publicKey, EnrollCallback done) override;
    void signOut(DoneCallback done) override;
    void fetchChanges(const SyncLink &link, qint64 cursor, int limit, ChangesCallback done) override;
    void pushOperations(const SyncLink &link, const QList<SyncOperation> &operations, OperationsCallback done) override;
    void announceAsset(const SyncLink &link, const RemoteAsset &asset, AnnounceCallback done) override;
    void uploadAsset(const SyncLink &link, const AssetAnnouncement &where, const QString &filePath, const QString &mime, DoneCallback done) override;
    void completeAsset(const SyncLink &link, const QString &assetId, DoneCallback done) override;
    void fetchAssetInfo(const SyncLink &link, const QString &assetId, AssetCallback done) override;
    void downloadAsset(const SyncLink &link, const QString &assetId, const QString &targetPath, qint64 expectedSize,
                       DownloadCallback done) override;

    // Message signé par le poste pour une requête (exposé pour les essais).
    static QByteArray signedMessage(const QString &installationId, const QByteArray &method, const QString &pathAndQuery,
                                    const QString &timestamp, const QString &nonce, const QByteArray &body);
    // Corps d'un lot : les manifestes y sont recopiés octet pour octet, tels qu'ils ont été hachés.
    static QByteArray operationsBody(const QList<SyncOperation> &operations);
    static QString idempotencyKey(const QList<SyncOperation> &operations);

private:
    struct Response {
        CloudError error;
        int status = 0;
        QJsonObject body;
    };
    using ResponseCallback = std::function<void(const Response &)>;

    void prepare(QNetworkRequest &request) const;
    void finish(QNetworkReply *reply, ResponseCallback done);
    void sessionRequest(const QByteArray &method, const QString &path, const QByteArray &body, ResponseCallback done);
    void signedRequest(const SyncLink &link, const QByteArray &method, const QString &pathAndQuery, const QByteArray &body,
                       const QString &idempotencyKey, ResponseCallback done);
    // Prépare une requête signée ; renvoie false (et renseigne `error`) si l'adresse ou la clé ne le permettent pas.
    bool buildSigned(const SyncLink &link, const QByteArray &method, const QString &pathAndQuery, const QByteArray &body,
                     QNetworkRequest *request, CloudError *error) const;
    static Response describe(QNetworkReply *reply, const QByteArray &raw);
    static RemoteAsset assetOf(const QJsonObject &object);
    QString sessionCsrfToken() const;
    void closeSession();

    InstallationKeyStore *m_keys = nullptr;
    QNetworkAccessManager *m_network = nullptr;      // requêtes signées, sans cookie
    QNetworkAccessManager *m_session = nullptr;      // session d'inscription
    QString m_sessionBase;
    int m_timeoutMs = 20000;
};

} // namespace lyne
