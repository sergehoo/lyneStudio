#include "cloud/HttpCloudBackend.h"

#include "cloud/InstallationKey.h"
#include "core/CanonicalJson.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSysInfo>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::CloudBackend", text);
}

QByteArray base64url(const QByteArray &bytes)
{
    return bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QString originOf(const QString &base)
{
    const QUrl url(base);
    QString origin = url.scheme() + QStringLiteral("://") + url.host();
    if (url.port() != -1)
        origin += QLatin1Char(':') + QString::number(url.port());
    return origin;
}

CloudError transportError(QNetworkReply *reply)
{
    CloudError error;
    switch (reply->error()) {
    case QNetworkReply::SslHandshakeFailedError:
        error.code = QStringLiteral("tls");
        error.message = tr("Le certificat du serveur n'a pas pu être vérifié : la liaison a été refusée.");
        break;
    case QNetworkReply::InsecureRedirectError:
    case QNetworkReply::TooManyRedirectsError:
        error.code = QStringLiteral("bad_response");
        error.message = tr("Le serveur a répondu par une redirection inattendue.");
        break;
    default:
        error.code = QStringLiteral("network");
        error.message = tr("Serveur injoignable (%1).").arg(reply->errorString());
        break;
    }
    return error;
}

} // namespace

// --- Adresse du serveur ----------------------------------------------------------------------

namespace CloudUrl {

bool isLoopback(const QString &host)
{
    if (host.compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0)
        return true;
    const QHostAddress address(host);
    return !address.isNull() && address.isLoopback();
}

QString normalize(const QString &input, QString *error)
{
    const auto refuse = [error](const QString &message) {
        if (error)
            *error = message;
        return QString();
    };
    const QString trimmed = input.trimmed();
    if (trimmed.isEmpty())
        return refuse(tr("Indiquez l'adresse du serveur Lyne Admin."));
    const QUrl url(trimmed, QUrl::StrictMode);
    if (!url.isValid() || url.host().isEmpty())
        return refuse(tr("Adresse invalide. Exemple : https://admin.mon-eglise.org"));
    if (!url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment())
        return refuse(tr("L'adresse ne doit contenir ni identifiants, ni paramètres."));

    const QString scheme = url.scheme().toLower();
    if (scheme == QLatin1String("http")) {
        // En clair, seulement vers ce poste : rien ne circule alors sur le réseau.
        if (!isLoopback(url.host()))
            return refuse(tr("Lyne ne parle à un serveur qu'en HTTPS : l'adresse doit commencer par https://"));
    } else if (scheme != QLatin1String("https")) {
        return refuse(tr("L'adresse doit commencer par https://"));
    }

    QString path = url.path();
    while (path.endsWith(QLatin1Char('/')))
        path.chop(1);
    // Segments simples seulement : ni « .. », ni caractère qui se réécrirait en route (le chemin est signé tel quel).
    static const QRegularExpression safePath(QStringLiteral("^(/[A-Za-z0-9_-][A-Za-z0-9._-]*)*$"));
    if (!safePath.match(path).hasMatch())
        return refuse(tr("Le chemin de l'adresse contient des caractères non pris en charge."));

    QString normalized = scheme + QStringLiteral("://") + url.host().toLower();
    if (url.host().contains(QLatin1Char(':')))  // IPv6 littérale
        normalized = scheme + QStringLiteral("://[") + url.host() + QLatin1Char(']');
    if (url.port() != -1)
        normalized += QLatin1Char(':') + QString::number(url.port());
    return normalized + path;
}

} // namespace CloudUrl

// --- Client HTTP --------------------------------------------------------------------------------

HttpCloudBackend::HttpCloudBackend(InstallationKeyStore *keys, QObject *parent)
    : CloudBackend(parent)
    , m_keys(keys)
    , m_network(new QNetworkAccessManager(this))
{
}

HttpCloudBackend::~HttpCloudBackend() = default;

void HttpCloudBackend::prepare(QNetworkRequest &request) const
{
    // Une redirection ne ferait que promener ailleurs une requête signée ou une session.
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(m_timeoutMs);
    request.setRawHeader("Accept", "application/json, application/problem+json");
    request.setHeader(QNetworkRequest::UserAgentHeader,
                      QStringLiteral("LyneStudio/%1 (%2)").arg(QCoreApplication::applicationVersion(), QSysInfo::productType()));
}

HttpCloudBackend::Response HttpCloudBackend::describe(QNetworkReply *reply, const QByteArray &raw)
{
    Response response;
    response.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (response.status == 0) {
        response.error = transportError(reply);
        return response;
    }
    response.body = QJsonDocument::fromJson(raw).object();
    response.error.httpStatus = response.status;
    if (response.status >= 200 && response.status < 300)
        return response;
    if (response.status >= 300 && response.status < 400) {
        response.error.code = QStringLiteral("bad_response");
        response.error.message = tr("Le serveur a répondu par une redirection (%1) : vérifiez l'adresse, qui doit être en https://")
                                     .arg(response.status);
    } else if (response.status >= 500) {
        response.error.code = QStringLiteral("server_error");
        response.error.message = tr("Le serveur a rencontré une erreur (%1). Réessai plus tard.").arg(response.status);
    } else {
        // Erreur décrite par le serveur (application/problem+json).
        response.error.code = response.body.value(QStringLiteral("code")).toString();
        if (response.error.code.isEmpty())
            response.error.code = QStringLiteral("bad_response");
        const QString detail = response.body.value(QStringLiteral("detail")).toString();
        const QString title = response.body.value(QStringLiteral("title")).toString();
        response.error.message = !detail.isEmpty() ? detail
            : !title.isEmpty() ? title : tr("Réponse inattendue du serveur (%1).").arg(response.status);
    }
    return response;
}

void HttpCloudBackend::finish(QNetworkReply *reply, ResponseCallback done)
{
    QPointer<HttpCloudBackend> self(this);
    connect(reply, &QNetworkReply::finished, this, [self, reply, done = std::move(done)] {
        reply->deleteLater();
        if (!self)
            return;
        done(describe(reply, reply->readAll()));
    });
}

// --- Session d'inscription ---------------------------------------------------------------------

QString HttpCloudBackend::sessionCsrfToken() const
{
    if (!m_session)
        return {};
    const QList<QNetworkCookie> cookies = m_session->cookieJar()->cookiesForUrl(QUrl(m_sessionBase + QStringLiteral("/api/v1/")));
    for (const QNetworkCookie &cookie : cookies) {
        if (cookie.name() == "csrftoken")
            return QString::fromLatin1(cookie.value());
    }
    return {};
}

void HttpCloudBackend::closeSession()
{
    if (m_session) {
        m_session->deleteLater();  // les cookies de la session disparaissent avec lui
        m_session = nullptr;
    }
    m_sessionBase.clear();
}

void HttpCloudBackend::sessionRequest(const QByteArray &method, const QString &path, const QByteArray &body, ResponseCallback done)
{
    if (!m_session) {
        Response response;
        response.error = { QStringLiteral("not_signed_in"), 0, tr("Connectez-vous d'abord.") };
        done(response);
        return;
    }
    QNetworkRequest request(QUrl(m_sessionBase + path));
    prepare(request);
    if (method != "GET") {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        // Protection anti-CSRF du serveur : jeton de la session et origine de la requête.
        request.setRawHeader("X-CSRFToken", sessionCsrfToken().toLatin1());
        request.setRawHeader("Origin", originOf(m_sessionBase).toLatin1());
        request.setRawHeader("Referer", (originOf(m_sessionBase) + QLatin1Char('/')).toLatin1());
    }
    finish(m_session->sendCustomRequest(request, method, body), std::move(done));
}

void HttpCloudBackend::signIn(const QString &serverUrl, const QString &email, const QString &password, SignInCallback done)
{
    QString urlError;
    const QString base = CloudUrl::normalize(serverUrl, &urlError);
    if (base.isEmpty()) {
        done({ QStringLiteral("insecure_url"), 0, urlError }, {});
        return;
    }
    closeSession();
    m_session = new QNetworkAccessManager(this);
    m_sessionBase = base;

    // Le mot de passe ne vit que dans ce corps de requête.
    const QByteArray credentials = QJsonDocument(QJsonObject { { QStringLiteral("email"), email.trimmed() },
                                                               { QStringLiteral("password"), password } })
                                       .toJson(QJsonDocument::Compact);

    sessionRequest("GET", QStringLiteral("/api/v1/auth/csrf"), {}, [this, credentials, done](const Response &csrf) {
        if (!csrf.error.ok()) {
            closeSession();
            done(csrf.error, {});
            return;
        }
        sessionRequest("POST", QStringLiteral("/api/v1/auth/login"), credentials, [this, done](const Response &login) {
            if (!login.error.ok()) {
                closeSession();
                done(login.error, {});
                return;
            }
            sessionRequest("GET", QStringLiteral("/api/v1/me"), {}, [this, done](const Response &me) {
                if (!me.error.ok()) {
                    closeSession();
                    done(me.error, {});
                    return;
                }
                QList<CloudOrganization> organizations;
                const QJsonArray memberships = me.body.value(QStringLiteral("organizations")).toArray();
                for (const QJsonValue &value : memberships) {
                    const QJsonObject membership = value.toObject();
                    CloudOrganization organization;
                    organization.id = membership.value(QStringLiteral("organization_id")).toString();
                    organization.name = membership.value(QStringLiteral("name")).toString();
                    organization.role = membership.value(QStringLiteral("role")).toString();
                    organization.canEnroll = membership.value(QStringLiteral("permissions")).toArray()
                                                 .contains(QStringLiteral("devices.enroll"));
                    if (!organization.id.isEmpty())
                        organizations.append(organization);
                }
                done({}, organizations);
            });
        });
    });
}

void HttpCloudBackend::enroll(const QString &organizationId, const QString &name, const QByteArray &publicKey, EnrollCallback done)
{
    const QByteArray body = QJsonDocument(QJsonObject {
                                              { QStringLiteral("name"), name.trimmed().left(120) },
                                              { QStringLiteral("platform"), QSysInfo::prettyProductName().left(80) },
                                              { QStringLiteral("app_version"), QCoreApplication::applicationVersion().left(40) },
                                              { QStringLiteral("public_key"), QString::fromLatin1(base64url(publicKey)) },
                                          })
                                .toJson(QJsonDocument::Compact);
    sessionRequest("POST", QStringLiteral("/api/v1/organizations/%1/installations").arg(organizationId), body,
                   [done](const Response &response) {
                       if (!response.error.ok()) {
                           done(response.error, {});
                           return;
                       }
                       const QString id = response.body.value(QStringLiteral("id")).toString();
                       if (id.isEmpty()) {
                           done({ QStringLiteral("bad_response"), response.status, tr("Réponse inattendue du serveur à l'inscription.") }, {});
                           return;
                       }
                       done({}, id);
                   });
}

void HttpCloudBackend::signOut(DoneCallback done)
{
    if (!m_session) {
        done({});
        return;
    }
    sessionRequest("POST", QStringLiteral("/api/v1/auth/logout"), "{}", [this, done](const Response &response) {
        closeSession();  // quoi que le serveur ait répondu, ce poste oublie la session
        done(response.error);
    });
}

// --- Requêtes signées ---------------------------------------------------------------------------

QByteArray HttpCloudBackend::signedMessage(const QString &installationId, const QByteArray &method, const QString &pathAndQuery,
                                           const QString &timestamp, const QString &nonce, const QByteArray &body)
{
    QByteArray message = "lyne-sync-v1\n";
    message += installationId.toUtf8() + '\n';
    message += method.toUpper() + '\n';
    message += pathAndQuery.toUtf8() + '\n';
    message += timestamp.toUtf8() + '\n';
    message += nonce.toUtf8() + '\n';
    message += QCryptographicHash::hash(body, QCryptographicHash::Sha256).toHex();
    return message;
}

bool HttpCloudBackend::buildSigned(const SyncLink &link, const QByteArray &method, const QString &pathAndQuery, const QByteArray &body,
                                   QNetworkRequest *request, CloudError *error) const
{
    QString urlError;
    const QString base = CloudUrl::normalize(link.serverUrl, &urlError);
    if (base.isEmpty()) {
        *error = { QStringLiteral("insecure_url"), 0, urlError };
        return false;
    }
    const QUrl url(base + pathAndQuery);
    // Ce que le serveur verra et vérifiera : le chemin complet, préfixe compris.
    QString signedPath = url.path(QUrl::FullyEncoded);
    if (url.hasQuery())
        signedPath += QLatin1Char('?') + url.query(QUrl::FullyEncoded);

    const QString timestamp = QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyy-MM-ddTHH:mm:ss")) + QLatin1Char('Z');
    QByteArray random(18, Qt::Uninitialized);
    QRandomGenerator::system()->generate(random.begin(), random.end());
    const QString nonce = QString::fromLatin1(base64url(random));

    QString keyError;
    const QByteArray signature = m_keys ? m_keys->sign(link.keyLabel, signedMessage(link.installationId, method, signedPath, timestamp, nonce, body), &keyError)
                                        : QByteArray();
    if (signature.isEmpty()) {
        *error = { QStringLiteral("key_unavailable"), 0,
                   tr("La clé de ce poste est inutilisable : %1").arg(keyError.isEmpty() ? tr("clé introuvable") : keyError) };
        return false;
    }

    *request = QNetworkRequest(url);
    prepare(*request);
    // Ni cookie envoyé, ni cookie gardé : la signature est la seule preuve.
    request->setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request->setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request->setRawHeader("X-Lyne-Installation", link.installationId.toLatin1());
    request->setRawHeader("X-Lyne-Timestamp", timestamp.toLatin1());
    request->setRawHeader("X-Lyne-Nonce", nonce.toLatin1());
    request->setRawHeader("X-Lyne-Signature", base64url(signature));
    return true;
}

void HttpCloudBackend::signedRequest(const SyncLink &link, const QByteArray &method, const QString &pathAndQuery,
                                     const QByteArray &body, const QString &idempotencyKey, ResponseCallback done)
{
    Response refused;
    QNetworkRequest request;
    if (!buildSigned(link, method, pathAndQuery, body, &request, &refused.error)) {
        done(refused);
        return;
    }
    if (!idempotencyKey.isEmpty())
        request.setRawHeader("Idempotency-Key", idempotencyKey.toLatin1());
    if (method != "GET")
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    finish(m_network->sendCustomRequest(request, method, body), std::move(done));
}

void HttpCloudBackend::fetchChanges(const SyncLink &link, qint64 cursor, int limit, ChangesCallback done)
{
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/changes?cursor=%2&limit=%3")
                             .arg(link.organizationId).arg(cursor).arg(limit);
    signedRequest(link, "GET", path, {}, {}, [done](const Response &response) {
        ChangesPage page;
        if (!response.error.ok()) {
            done(response.error, page);
            return;
        }
        if (!response.body.contains(QStringLiteral("changes")) || !response.body.contains(QStringLiteral("next_cursor"))) {
            done({ QStringLiteral("bad_response"), response.status, tr("Réponse inattendue du serveur (fil des changements).") }, page);
            return;
        }
        const QJsonArray changes = response.body.value(QStringLiteral("changes")).toArray();
        for (const QJsonValue &value : changes) {
            const QJsonObject object = value.toObject();
            RemoteChange change;
            change.seq = object.value(QStringLiteral("seq")).toInteger();
            change.resource = object.value(QStringLiteral("resource")).toString();
            change.resourceId = object.value(QStringLiteral("resource_id")).toString();
            change.revision = object.value(QStringLiteral("revision")).toInt();
            change.change = object.value(QStringLiteral("change")).toString();
            change.title = object.value(QStringLiteral("title")).toString();
            change.checksum = object.value(QStringLiteral("checksum")).toString();
            change.hasManifest = object.value(QStringLiteral("manifest")).isObject();
            change.manifest = object.value(QStringLiteral("manifest")).toObject();
            page.changes.append(change);
        }
        page.nextCursor = response.body.value(QStringLiteral("next_cursor")).toInteger();
        page.hasMore = response.body.value(QStringLiteral("has_more")).toBool();
        done({}, page);
    });
}

QByteArray HttpCloudBackend::operationsBody(const QList<SyncOperation> &operations)
{
    const auto quoted = [](const QString &text) { return CanonicalJson::serialize(QJsonValue(text)); };
    QByteArray body = "{\"operations\":[";
    bool first = true;
    for (const SyncOperation &operation : operations) {
        if (!first)
            body += ',';
        first = false;
        body += "{\"action\":" + quoted(operation.action);
        body += ",\"base_revision\":" + QByteArray::number(operation.baseRevision);
        body += ",\"checksum\":" + quoted(operation.checksum);
        body += ",\"id\":" + quoted(operation.operationId);
        body += ",\"manifest\":" + operation.manifest;  // octets figés à la publication, ceux de l'empreinte
        body += ",\"resource\":\"show\"";
        body += ",\"resource_id\":" + quoted(operation.serviceId);
        body += ",\"title\":" + quoted(operation.title);
        body += '}';
    }
    body += "]}";
    return body;
}

QString HttpCloudBackend::idempotencyKey(const QList<SyncOperation> &operations)
{
    // Le même lot, rejoué, porte la même clé ; un lot composé autrement en porte une autre.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    for (const SyncOperation &operation : operations) {
        hash.addData(operation.operationId.toUtf8());
        hash.addData("\n");
    }
    return QString::fromLatin1(hash.result().toHex());
}

void HttpCloudBackend::pushOperations(const SyncLink &link, const QList<SyncOperation> &operations, OperationsCallback done)
{
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/operations").arg(link.organizationId);
    signedRequest(link, "POST", path, operationsBody(operations), idempotencyKey(operations), [done](const Response &response) {
        // Un lot qui contient un conflit répond 409 mais détaille chaque opération : ce n'est pas un échec d'envoi.
        const bool detailed = response.body.value(QStringLiteral("results")).isArray()
            && (response.error.ok() || response.error.code == QLatin1String("revision_conflict"));
        if (!detailed) {
            done(response.error.ok() ? CloudError { QStringLiteral("bad_response"), response.status, tr("Réponse inattendue du serveur (envoi).") }
                                     : response.error,
                 {});
            return;
        }
        QList<OperationResult> results;
        const QJsonArray array = response.body.value(QStringLiteral("results")).toArray();
        for (const QJsonValue &value : array) {
            const QJsonObject object = value.toObject();
            OperationResult result;
            result.operationId = object.value(QStringLiteral("id")).toString();
            result.result = object.value(QStringLiteral("result")).toString();
            result.originalResult = object.value(QStringLiteral("original_result")).toString();
            result.code = object.value(QStringLiteral("code")).toString();
            result.detail = object.value(QStringLiteral("detail")).toString();
            result.revision = object.value(QStringLiteral("revision")).toInt();
            result.checksum = object.value(QStringLiteral("checksum")).toString();
            result.currentRevision = object.value(QStringLiteral("current_revision")).toInt();
            result.currentChecksum = object.value(QStringLiteral("current_checksum")).toString();
            results.append(result);
        }
        done({}, results);
    });
}

// --- Médias ---------------------------------------------------------------------------------------

RemoteAsset HttpCloudBackend::assetOf(const QJsonObject &object)
{
    RemoteAsset asset;
    asset.id = object.value(QStringLiteral("id")).toString();
    asset.name = object.value(QStringLiteral("name")).toString();
    asset.kind = object.value(QStringLiteral("kind")).toString();
    asset.mime = object.value(QStringLiteral("mime")).toString();
    asset.size = object.value(QStringLiteral("size")).toInteger();
    asset.sha256 = object.value(QStringLiteral("sha256")).toString();
    const QJsonObject provenance = object.value(QStringLiteral("provenance")).toObject();
    asset.source = provenance.value(QStringLiteral("source")).toString();
    asset.license = provenance.value(QStringLiteral("license")).toString();
    asset.rightsStatus = provenance.value(QStringLiteral("rights_status")).toString();
    return asset;
}

void HttpCloudBackend::announceAsset(const SyncLink &link, const RemoteAsset &asset, AnnounceCallback done)
{
    QJsonObject provenance { { QStringLiteral("rights_status"), asset.rightsStatus.isEmpty() ? QStringLiteral("unknown") : asset.rightsStatus } };
    if (!asset.source.isEmpty())
        provenance.insert(QStringLiteral("source"), asset.source.left(300));
    if (!asset.license.isEmpty())
        provenance.insert(QStringLiteral("license"), asset.license.left(300));
    const QByteArray body = CanonicalJson::serialize(QJsonObject {
        { QStringLiteral("id"), asset.id },
        { QStringLiteral("name"), asset.name.left(200) },
        { QStringLiteral("kind"), asset.kind },
        { QStringLiteral("mime"), asset.mime },
        { QStringLiteral("size"), asset.size },
        { QStringLiteral("sha256"), asset.sha256 },
        { QStringLiteral("provenance"), provenance },
    });
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/assets").arg(link.organizationId);
    signedRequest(link, "POST", path, body, {}, [done](const Response &response) {
        AssetAnnouncement announcement;
        if (!response.error.ok()) {
            done(response.error, announcement);
            return;
        }
        const QString status = response.body.value(QStringLiteral("status")).toString();
        announcement.present = status == QLatin1String("present");
        announcement.uploadUrl = response.body.value(QStringLiteral("upload_url")).toString();
        announcement.uploadMethod = response.body.value(QStringLiteral("upload_method")).toString();
        if (!announcement.present && (status != QLatin1String("upload") || announcement.uploadUrl.isEmpty())) {
            done({ QStringLiteral("bad_response"), response.status, tr("Réponse inattendue du serveur (annonce d'un média).") }, announcement);
            return;
        }
        done({}, announcement);
    });
}

void HttpCloudBackend::uploadAsset(const SyncLink &link, const AssetAnnouncement &where, const QString &filePath, const QString &mime, DoneCallback done)
{
    // Le fichier ne part que vers le serveur auquel ce poste est relié, jamais vers une adresse tierce.
    const QUrl target(where.uploadUrl);
    const QUrl base(CloudUrl::normalize(link.serverUrl));
    if (!target.isValid() || base.isEmpty() || target.scheme() != base.scheme() || target.host() != base.host()
        || target.port(-1) != base.port(-1)) {
        done({ QStringLiteral("bad_response"), 0, tr("Le serveur a indiqué une adresse de dépôt qui n'est pas la sienne : rien n'a été envoyé.") });
        return;
    }
    auto *file = new QFile(filePath);
    if (!file->open(QIODevice::ReadOnly)) {
        const QString reason = file->errorString();
        delete file;
        done({ QStringLiteral("file_unreadable"), 0, tr("Le fichier n'a pas pu être lu : %1").arg(reason) });
        return;
    }
    QNetworkRequest request(target);
    prepare(request);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setHeader(QNetworkRequest::ContentTypeHeader, mime);
    request.setHeader(QNetworkRequest::ContentLengthHeader, file->size());
    // Le fichier est lu au fil de l'envoi : il n'est jamais chargé en entier en mémoire.
    QNetworkReply *reply = m_network->sendCustomRequest(request, where.uploadMethod.isEmpty() ? QByteArray("PUT") : where.uploadMethod.toLatin1(), file);
    file->setParent(reply);
    finish(reply, [done](const Response &response) { done(response.error); });
}

void HttpCloudBackend::completeAsset(const SyncLink &link, const QString &assetId, DoneCallback done)
{
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/assets/%2/complete").arg(link.organizationId, assetId);
    signedRequest(link, "POST", path, "{}", {}, [done](const Response &response) { done(response.error); });
}

void HttpCloudBackend::fetchAssetInfo(const SyncLink &link, const QString &assetId, AssetCallback done)
{
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/assets/%2").arg(link.organizationId, assetId);
    signedRequest(link, "GET", path, {}, {}, [done](const Response &response) {
        if (!response.error.ok()) {
            done(response.error, {});
            return;
        }
        const RemoteAsset asset = assetOf(response.body);
        if (asset.id.isEmpty() || asset.sha256.size() != 64 || asset.size <= 0) {
            done({ QStringLiteral("bad_response"), response.status, tr("Réponse inattendue du serveur (fiche d'un média).") }, {});
            return;
        }
        done({}, asset);
    });
}

void HttpCloudBackend::downloadAsset(const SyncLink &link, const QString &assetId, const QString &targetPath, qint64 expectedSize,
                                     DownloadCallback done)
{
    const QString path = QStringLiteral("/api/v1/organizations/%1/sync/assets/%2/content").arg(link.organizationId, assetId);
    QNetworkRequest request;
    CloudError refusal;
    if (!buildSigned(link, "GET", path, {}, &request, &refusal)) {
        done(refusal, 0, {});
        return;
    }
    request.setRawHeader("Accept", "*/*");

    // État du transfert, partagé par les rappels de la réponse.
    struct Transfer {
        QFile file;
        QCryptographicHash hash { QCryptographicHash::Sha256 };
        QByteArray refusalBody;     // corps d'une réponse d'erreur, gardé pour en lire le motif
        qint64 bytes = 0;
        bool writeFailed = false;
        bool tooLong = false;
    };
    auto transfer = std::make_shared<Transfer>();
    transfer->file.setFileName(targetPath);
    if (!transfer->file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        done({ QStringLiteral("file_unwritable"), 0, tr("Le fichier reçu n'a pas pu être écrit : %1").arg(transfer->file.errorString()) }, 0, {});
        return;
    }

    QNetworkReply *reply = m_network->get(request);
    connect(reply, &QNetworkReply::readyRead, this, [reply, transfer, expectedSize] {
        if (transfer->tooLong)
            return;
        const QByteArray chunk = reply->readAll();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200) {
            if (transfer->refusalBody.size() < 64 * 1024)
                transfer->refusalBody += chunk;
            return;
        }
        if (transfer->bytes + chunk.size() > expectedSize) {
            // Plus que la taille annoncée : on n'écrit pas un octet de plus, et on coupe.
            transfer->tooLong = true;
            reply->abort();
            return;
        }
        // Écrit au fil de l'eau : le fichier n'est jamais tenu en entier en mémoire.
        transfer->hash.addData(chunk);
        transfer->bytes += chunk.size();
        if (transfer->file.write(chunk) != chunk.size())
            transfer->writeFailed = true;
    });
    QPointer<HttpCloudBackend> self(this);
    connect(reply, &QNetworkReply::finished, this, [self, reply, transfer, targetPath, done] {
        reply->deleteLater();
        transfer->file.close();
        if (!self)
            return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool complete = status == 200 && reply->error() == QNetworkReply::NoError && !transfer->writeFailed && !transfer->tooLong;
        if (complete) {
            done({}, transfer->bytes, QString::fromLatin1(transfer->hash.result().toHex()));
            return;
        }
        QFile::remove(targetPath);   // rien de partiel ne reste sur le disque
        if (transfer->tooLong) {
            done({ QStringLiteral("asset_too_long"), 0, tr("Le serveur a envoyé plus de données qu'annoncé : la réception a été abandonnée.") }, 0, {});
            return;
        }
        if (transfer->writeFailed) {
            done({ QStringLiteral("file_unwritable"), 0, tr("Le fichier reçu n'a pas pu être écrit (disque plein ?).") }, 0, {});
            return;
        }
        CloudError error = describe(reply, transfer->refusalBody).error;
        if (status == 200) {
            // Réponse commencée puis coupée en route.
            error = { QStringLiteral("network"), 0, tr("La réception a été interrompue (%1).").arg(reply->errorString()) };
        } else if (error.ok()) {
            error = { QStringLiteral("bad_response"), status, tr("Réponse inattendue du serveur (%1).").arg(status) };
        }
        done(error, 0, {});
    });
}

} // namespace lyne
