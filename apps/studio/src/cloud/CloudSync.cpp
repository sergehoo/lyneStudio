#include "cloud/CloudSync.h"

#include "cloud/InstallationKey.h"
#include "core/CanonicalJson.h"
#include "core/Journal.h"
#include "data/Library.h"
#include "data/ShowPackage.h"
#include "outputs/NativeWindowTools.h"
#include "presentation/ServiceDocument.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QLocale>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSet>
#include <QStorageInfo>
#include <QUrl>
#include <QtConcurrent>

namespace lyne {

namespace {

const QString kCategory = QStringLiteral("synchronisation");
const QString kActive = QStringLiteral("active");
const QString kRevoked = QStringLiteral("revoked");

const QString kSynced = QStringLiteral("synced");
const QString kConflict = QStringLiteral("conflict");
const QString kUpdate = QStringLiteral("update");
const QString kRejected = QStringLiteral("rejected");
const QString kIgnored = QStringLiteral("ignored");

const QString kUploaded = QStringLiteral("uploaded");
const QString kDownloaded = QStringLiteral("downloaded");
const QString kReceived = QStringLiteral("received");
const QString kAbsent = QStringLiteral("absent");
const QString kDiffers = QStringLiteral("differs");
const QString kRefused = QStringLiteral("refused");
const QString kUnreadable = QStringLiteral("unreadable");

// Empreinte d'un fichier, lue par morceaux : appelée hors du fil de l'interface.
QString hashFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file))
        return {};
    return QString::fromLatin1(hash.result().toHex());
}

QString sizeText(qint64 bytes)
{
    return QLocale().formattedDataSize(bytes, 1, QLocale::DataSizeTraditionalFormat);
}

void clearRemote(SyncServiceState &state)
{
    state.remoteRevision = 0;
    state.remoteChecksum.clear();
    state.remoteTitle.clear();
    state.remoteManifest.clear();
    state.message.clear();
}

} // namespace

CloudSync::CloudSync(Library *library, ServiceDocument *document, CloudBackend *backend, InstallationKeyStore *keys, QObject *parent)
    : QObject(parent)
    , m_library(library)
    , m_document(document)
    , m_backend(backend)
    , m_keys(keys)
    , m_store(&library->database())
{
    m_timer.setSingleShot(true);
    connect(&m_timer, &QTimer::timeout, this, &CloudSync::beginCycle);
    if (m_library->isOpen())
        m_link = m_store.link();
    connect(m_library, &Library::servicesChanged, this, &CloudSync::refresh);
    connect(m_library, &Library::mediaChanged, this, &CloudSync::changed);

    m_displayAsleep = [] { return native::isMainDisplayAsleep(); };
    // Contrôle de lecture par défaut : le même test de décodage réel qu'à l'import d'un fichier.
    m_verify = [this](const QString &path, std::function<void(const MediaProbeResult &)> done) {
        auto *probe = new MediaProbe(this);
        connect(probe, &MediaProbe::finished, this, [probe, done](const MediaProbeResult &result) {
            probe->deleteLater();
            done(result);
        });
        probe->start(QUrl::fromLocalFile(path));
    };
}

void CloudSync::setIntervals(int normalMs, int firstRetryMs, int maxRetryMs)
{
    m_normalMs = normalMs;
    m_firstRetryMs = firstRetryMs;
    m_maxRetryMs = maxRetryMs;
}

void CloudSync::start()
{
    m_started = true;
    if (isLinked() && m_link.status == kActive)
        schedule(2000);
}

void CloudSync::schedule(int delayMs)
{
    if (!m_started || m_normalMs <= 0 || !isLinked() || m_link.status != kActive)
        return;
    m_timer.start(delayMs);
}

// --- État ------------------------------------------------------------------------------------

bool CloudSync::isAvailable() const
{
    return m_keys && m_keys->isAvailable() && m_library->isOpen();
}

QString CloudSync::unavailableReason() const
{
    if (!m_library->isOpen())
        return tr("La bibliothèque locale n'est pas ouverte.");
    if (!m_keys || !m_keys->isAvailable())
        return tr("La clé de ce poste ne peut pas être protégée sur cette plateforme (%1) : "
                  "la synchronisation n'y est pas disponible.")
            .arg(m_keys ? m_keys->description() : tr("aucun magasin de clés"));
    return {};
}

QString CloudSync::keyLocation() const
{
    return m_keys ? m_keys->description() : QString();
}

QString CloudSync::keyFingerprint() const
{
    // Les 16 premiers caractères, groupés : de quoi comparer avec ce que montre Lyne Admin.
    const QString head = m_link.keyFingerprint.left(16);
    QStringList groups;
    for (int i = 0; i < head.size(); i += 4)
        groups << head.mid(i, 4);
    return groups.join(QLatin1Char(' '));
}

int CloudSync::pendingCount() const
{
    return isLinked() ? m_store.pendingCount() : 0;
}

QString CloudSync::status() const
{
    if (!isLinked())
        return QStringLiteral("unlinked");
    if (m_link.status == kRevoked)
        return QStringLiteral("revoked");
    if (m_busy)
        return QStringLiteral("syncing");
    if (m_cycleErrorCode == QLatin1String("network") || m_cycleErrorCode == QLatin1String("server_error"))
        return QStringLiteral("offline");
    if (!m_cycleErrorCode.isEmpty())
        return QStringLiteral("error");
    return QStringLiteral("idle");
}

QString CloudSync::statusText() const
{
    const QString current = status();
    const int pending = pendingCount();
    if (current == QLatin1String("unlinked"))
        return tr("Ce poste n'est relié à aucune organisation. Il fonctionne seul, comme toujours.");
    if (current == QLatin1String("revoked"))
        return tr("Ce poste a été révoqué par son organisation : il ne se synchronise plus. Le direct n'est pas concerné.");
    if (current == QLatin1String("syncing"))
        return m_activity.isEmpty() ? tr("Synchronisation en cours…") : m_activity;
    if (current == QLatin1String("offline")) {
        return pending > 0
            ? tr("Serveur injoignable : %n publication(s) en attente, envoyée(s) dès son retour. %1", nullptr, pending).arg(m_cycleError)
            : tr("Serveur injoignable. Le poste continue seul. %1").arg(m_cycleError);
    }
    if (current == QLatin1String("error"))
        return tr("Synchronisation impossible : %1").arg(m_cycleError);
    if (pending > 0)
        return tr("%n publication(s) en attente d'envoi.", nullptr, pending);
    return tr("À jour avec Lyne Admin.");
}

QString CloudSync::chipText() const
{
    const QString current = status();
    const int pending = pendingCount();
    const int attention = attentionCount();
    if (current == QLatin1String("unlinked"))
        return tr("Lyne Admin : non relié");
    if (current == QLatin1String("revoked"))
        return tr("Lyne Admin : poste révoqué");
    if (attention > 0)
        return tr("Lyne Admin : %n à traiter", nullptr, attention);
    if (current == QLatin1String("syncing"))
        return tr("Lyne Admin : synchronisation…");
    if (current == QLatin1String("offline"))
        return pending > 0 ? tr("Lyne Admin : hors ligne, %n en attente", nullptr, pending) : tr("Lyne Admin : hors ligne");
    if (current == QLatin1String("error"))
        return tr("Lyne Admin : erreur");
    if (pending > 0)
        return tr("Lyne Admin : %n en attente", nullptr, pending);
    return tr("Lyne Admin : à jour");
}

QString CloudSync::lastSyncText() const
{
    if (!m_link.lastSyncAt.isValid())
        return tr("jamais");
    return QLocale().toString(m_link.lastSyncAt.toLocalTime(), QStringLiteral("d MMM, HH:mm:ss"));
}

QJsonObject CloudSync::manifestOf(const Service &service)
{
    QJsonObject manifest = service.toJson();
    manifest.remove(QStringLiteral("status"));
    return manifest;
}

QString CloudSync::checksumOf(const Service &service) const
{
    return CanonicalJson::checksum(manifestOf(service));
}

QStringList CloudSync::mediaOf(const Service &service)
{
    // Seulement ce que cite le contenu du service : les thèmes personnels ne sont pas synchronisés.
    return ShowPackage::referencedMedia(service, {});
}

QString CloudSync::safeFileName(const QString &name)
{
    // Le nom vient du serveur : on n'en garde que ce qui fait un nom de fichier ordinaire.
    const QString leaf = name.section(QLatin1Char('/'), -1).section(QLatin1Char('\\'), -1).trimmed();
    QString base = QFileInfo(leaf).completeBaseName();
    QString extension = QFileInfo(leaf).suffix().toLower();
    static const QRegularExpression unsafe(QStringLiteral("[^\\p{L}\\p{N} ._-]"));
    base.replace(unsafe, QStringLiteral("_"));
    while (base.startsWith(QLatin1Char('.')) || base.startsWith(QLatin1Char(' ')))
        base.remove(0, 1);
    base = base.left(80).trimmed();
    if (base.isEmpty())
        base = QStringLiteral("media");
    static const QRegularExpression plainExtension(QStringLiteral("^[a-z0-9]{1,8}$"));
    if (!plainExtension.match(extension).hasMatch())
        extension = QStringLiteral("bin");
    return base + QLatin1Char('.') + extension;
}

CloudSync::Cached CloudSync::cached(const ServiceSummary &summary) const
{
    const auto known = m_cache.constFind(summary.id);
    if (known != m_cache.constEnd() && known->revision == summary.revision)
        return *known;
    const Service service = m_library->service(summary.id);
    const Cached entry { summary.revision, checksumOf(service), mediaOf(service) };
    m_cache.insert(summary.id, entry);
    return entry;
}

// Ce qu'il faut savoir des médias d'un service : combien, et lesquels manquent encore.
QString CloudSync::mediaNoteFor(const QStringList &mediaIds, bool published, bool *warning) const
{
    *warning = false;
    if (mediaIds.isEmpty())
        return {};
    int toReceive = 0;
    int notOnServer = 0;
    int unreadable = 0;
    int waitingCheck = 0;
    int missingHere = 0;
    int notSent = 0;
    int toSend = 0;
    for (const QString &id : mediaIds) {
        const MediaAsset asset = m_library->mediaAsset(id);
        const SyncMediaState media = m_store.mediaState(id);
        if (!asset.id.isEmpty()) {
            if (!asset.exists())
                ++missingHere;
            else if (media.state == kDiffers || media.state == kRefused)
                ++notSent;
            else if (published && media.state != kUploaded && media.state != kDownloaded)
                ++toSend;   // le serveur ne l'a pas encore reçu de ce poste
            continue;
        }
        if (media.state == kUnreadable)
            ++unreadable;
        else if (media.state == kReceived)
            ++waitingCheck;
        else if (media.state == kAbsent)
            ++notOnServer;
        else
            ++toReceive;
    }
    QStringList parts { tr("%n média(s)", nullptr, int(mediaIds.size())) };
    if (toReceive > 0) {
        parts << (m_onAir && m_onAir() ? tr("%n à recevoir une fois l'antenne rendue", nullptr, toReceive)
                                       : tr("%n à recevoir", nullptr, toReceive));
    }
    if (waitingCheck > 0)
        parts << tr("%n reçu(s), contrôle de lecture en attente (écran en veille)", nullptr, waitingCheck);
    if (notOnServer > 0)
        parts << tr("%n pas encore sur le serveur", nullptr, notOnServer);
    if (unreadable > 0)
        parts << tr("%n illisible(s) sur ce poste", nullptr, unreadable);
    if (missingHere > 0)
        parts << tr("%n fichier(s) manquant(s) sur ce poste", nullptr, missingHere);
    if (toSend > 0)
        parts << tr("%n à envoyer", nullptr, toSend);
    if (notSent > 0)
        parts << tr("%n non envoyé(s)", nullptr, notSent);
    *warning = notOnServer + unreadable + missingHere + notSent > 0;
    return parts.join(QStringLiteral(" · "));
}

QString CloudSync::stateFor(const SyncServiceState &state, bool pending, const QString &localChecksum) const
{
    if (!state.isValid())
        return pending ? QStringLiteral("queued") : QStringLiteral("local");
    if (state.state == kConflict)
        return kConflict;
    const bool modified = localChecksum != state.localChecksum;
    if (state.state == kUpdate)
        return modified ? kConflict : kUpdate;  // modifié depuis la réception : ce n'est plus une simple mise à jour
    if (state.state == kRejected)
        return kRejected;
    if (pending)
        return QStringLiteral("queued");
    return modified ? QStringLiteral("modified") : kSynced;
}

QString CloudSync::serviceStateOf(const QString &serviceId) const
{
    if (!isLinked() || !m_library->hasService(serviceId))
        return QStringLiteral("local");
    return stateFor(m_store.serviceState(serviceId), m_store.pendingFor(serviceId).isValid(),
                    checksumOf(m_library->service(serviceId)));
}

int CloudSync::attentionCount() const
{
    if (!isLinked())
        return 0;
    int count = 0;
    const QList<SyncServiceState> states = m_store.serviceStates();
    for (const SyncServiceState &state : states) {
        if (state.state == kConflict || state.state == kUpdate || state.state == kRejected)
            ++count;
    }
    return count;
}

QVariantList CloudSync::services() const
{
    QVariantList rows;
    if (!isLinked())
        return rows;
    QHash<QString, SyncServiceState> states;
    for (const SyncServiceState &state : m_store.serviceStates())
        states.insert(state.serviceId, state);
    QSet<QString> pending;
    for (const SyncOperation &operation : m_store.pending())
        pending.insert(operation.serviceId);

    const bool revoked = m_link.status == kRevoked;
    const QString openId = m_document && m_document->isOpen() ? m_document->service().id : QString();
    const bool onAir = m_onAir && m_onAir();

    const QList<ServiceSummary> summaries = m_library->services();
    for (const ServiceSummary &summary : summaries) {
        const SyncServiceState state = states.value(summary.id);
        const Cached entry = cached(summary);
        const QString effective = stateFor(state, pending.contains(summary.id), entry.checksum);
        bool mediaWarning = false;
        const QString mediaNote = mediaNoteFor(entry.media, state.isValid(), &mediaWarning);
        const bool live = onAir && summary.id == openId;

        QString label;
        QString detail;
        if (effective == QLatin1String("local")) {
            label = tr("Sur ce poste seulement");
        } else if (effective == kSynced) {
            label = tr("Publié — révision %1").arg(state.baseRevision);
        } else if (effective == QLatin1String("modified")) {
            label = tr("Modifié depuis la révision %1").arg(state.baseRevision);
        } else if (effective == QLatin1String("queued")) {
            label = tr("En attente d'envoi");
            detail = tr("La publication est gardée sur ce poste et partira dès que le serveur répondra.");
        } else if (effective == kConflict) {
            label = tr("Conflit avec la révision %1").arg(state.remoteRevision);
            detail = tr("Le service a changé sur ce poste et sur le serveur. Rien n'a été écrasé : choisissez la version à garder.");
        } else if (effective == kUpdate) {
            label = tr("Révision %1 reçue").arg(state.remoteRevision);
            detail = live ? tr("Ce service est à l'antenne : appliquez la version reçue après le direct.")
                          : tr("Ce service est ouvert : la version reçue ne le remplace pas sans vous.");
        } else if (effective == kRejected) {
            label = tr("Publication refusée");
            detail = state.message;
        }

        QString publishHint;
        if (revoked)
            publishHint = tr("Ce poste a été révoqué : il ne peut plus publier.");
        else if (effective == kConflict)
            publishHint = tr("Résolvez d'abord le conflit.");
        else if (effective == kUpdate)
            publishHint = tr("Appliquez d'abord la révision reçue.");
        else if (effective == kSynced)
            publishHint = tr("Rien n'a changé depuis la dernière publication.");
        else if (effective == QLatin1String("queued"))
            publishHint = tr("Déjà en attente d'envoi.");

        rows.append(QVariantMap {
            { QStringLiteral("serviceId"), summary.id },
            { QStringLiteral("name"), summary.name },
            { QStringLiteral("date"), summary.date.isValid() ? QLocale().toString(summary.date, QStringLiteral("d MMMM yyyy")) : QString() },
            { QStringLiteral("state"), effective },
            { QStringLiteral("stateLabel"), label },
            { QStringLiteral("detail"), detail },
            { QStringLiteral("canPublish"), publishHint.isEmpty() },
            { QStringLiteral("publishHint"), publishHint },
            { QStringLiteral("canResolve"), effective == kConflict && !revoked },
            { QStringLiteral("hasRemoteContent"), !state.remoteManifest.isEmpty() },
            { QStringLiteral("canApply"), effective == kUpdate && !live },
            { QStringLiteral("canReplace"), !live },
            { QStringLiteral("remoteRevision"), state.remoteRevision },
            { QStringLiteral("remoteTitle"), state.remoteTitle },
            { QStringLiteral("open"), summary.id == openId },
            { QStringLiteral("mediaNote"), mediaNote },
            { QStringLiteral("mediaWarning"), mediaWarning },
        });
    }
    return rows;
}

void CloudSync::reconcileDeletedServices()
{
    if (!isLinked())
        return;
    const QList<SyncServiceState> states = m_store.serviceStates();
    for (SyncServiceState state : states) {
        if (state.state == kIgnored || m_library->hasService(state.serviceId))
            continue;
        // Supprimé de ce poste : les révisions du serveur ne doivent pas le faire revenir.
        state.state = kIgnored;
        clearRemote(state);
        m_store.saveServiceState(state);
        m_store.removeOperationsFor(state.serviceId);
        m_cache.remove(state.serviceId);
        logInfo(kCategory, tr("Service supprimé de ce poste : il n'y sera plus synchronisé (il reste dans Lyne Admin)."));
    }
}

void CloudSync::refresh()
{
    if (!m_busy)
        reconcileDeletedServices();
    emit changed();
}

QVariantMap CloudSync::result(bool ok, const QString &message) const
{
    return { { QStringLiteral("ok"), ok }, { QStringLiteral("message"), message } };
}

// --- Inscription ------------------------------------------------------------------------------

void CloudSync::signIn(const QString &serverUrl, const QString &email, const QString &password)
{
    const auto refuse = [this](const QString &message) {
        m_enrollError = message;
        emit changed();
    };
    if (!isAvailable())
        return refuse(unavailableReason());
    if (isLinked())
        return refuse(tr("Ce poste est déjà relié à une organisation."));
    if (m_signingIn)
        return;
    QString urlError;
    const QString server = CloudUrl::normalize(serverUrl, &urlError);
    if (server.isEmpty())
        return refuse(urlError);
    if (email.trimmed().isEmpty() || password.isEmpty())
        return refuse(tr("Indiquez l'adresse e-mail et le mot de passe d'un compte de l'organisation."));

    m_signingIn = true;
    m_signedIn = false;
    m_organizations.clear();
    m_enrollError.clear();
    emit changed();
    m_backend->signIn(server, email, password, [this, server](const CloudError &error, const QList<CloudOrganization> &organizations) {
        m_signingIn = false;
        if (!error.ok()) {
            m_enrollError = error.message;
            logWarning(kCategory, tr("Connexion à Lyne Admin refusée (%1).").arg(error.code));
            emit changed();
            return;
        }
        m_signedIn = true;
        m_signInServer = server;
        bool anyAllowed = false;
        for (const CloudOrganization &organization : organizations) {
            anyAllowed = anyAllowed || organization.canEnroll;
            m_organizations.append(QVariantMap {
                { QStringLiteral("organizationId"), organization.id },
                { QStringLiteral("name"), organization.name },
                { QStringLiteral("role"), organization.role },
                { QStringLiteral("canEnroll"), organization.canEnroll },
            });
        }
        if (!anyAllowed) {
            m_enrollError = tr("Ce compte ne peut inscrire un poste dans aucune organisation : "
                               "il faut y être administrateur ou propriétaire.");
        }
        emit changed();
    });
}

void CloudSync::enroll(const QString &organizationId, const QString &stationName)
{
    const auto refuse = [this](const QString &message) {
        m_enrollError = message;
        emit changed();
    };
    if (!m_signedIn || m_signingIn)
        return refuse(tr("Connectez-vous d'abord."));
    if (stationName.trimmed().isEmpty())
        return refuse(tr("Donnez un nom à ce poste : il apparaîtra dans Lyne Admin."));
    QString organizationName;
    bool allowed = false;
    for (const QVariant &entry : std::as_const(m_organizations)) {
        const QVariantMap organization = entry.toMap();
        if (organization.value(QStringLiteral("organizationId")).toString() == organizationId) {
            organizationName = organization.value(QStringLiteral("name")).toString();
            allowed = organization.value(QStringLiteral("canEnroll")).toBool();
        }
    }
    if (!allowed)
        return refuse(tr("Ce compte ne peut pas inscrire de poste dans cette organisation."));

    // La clé naît dans le magasin protégé ; seule sa partie publique en sort.
    const QString label = newId();
    QString keyError;
    if (!m_keys->create(label, &keyError))
        return refuse(tr("La clé de ce poste n'a pas pu être créée : %1").arg(keyError));
    const QByteArray publicKey = m_keys->publicKey(label);

    m_signingIn = true;
    m_enrollError.clear();
    emit changed();
    const QString name = stationName.trimmed();
    m_backend->enroll(organizationId, name, publicKey,
                      [this, label, publicKey, organizationId, organizationName, name](const CloudError &error, const QString &installationId) {
        m_signingIn = false;
        if (!error.ok()) {
            m_keys->remove(label);  // pas de clé orpheline
            m_enrollError = error.message;
            emit changed();
            return;
        }
        SyncLink link;
        link.serverUrl = m_signInServer;
        link.organizationId = organizationId;
        link.organizationName = organizationName;
        link.installationId = installationId;
        link.installationName = name;
        link.keyLabel = label;
        link.keyFingerprint = QString::fromLatin1(QCryptographicHash::hash(publicKey, QCryptographicHash::Sha256).toHex());
        link.linkedAt = QDateTime::currentDateTimeUtc();
        if (!m_store.saveLink(link)) {
            m_keys->remove(label);
            m_enrollError = tr("Le lien n'a pas pu être enregistré sur ce poste : %1").arg(m_store.lastError());
            emit changed();
            return;
        }
        m_link = link;
        m_signedIn = false;
        m_organizations.clear();
        m_cycleError.clear();
        m_cycleErrorCode.clear();
        m_backend->signOut([](const CloudError &) {});
        logInfo(kCategory, tr("Poste « %1 » inscrit dans l'organisation « %2 ».").arg(name, organizationName));
        emit notice(QStringLiteral("info"), tr("Ce poste est relié à « %1 ».").arg(organizationName));
        emit changed();
        syncNow();
    });
}

void CloudSync::cancelSignIn()
{
    if (m_signedIn)
        m_backend->signOut([](const CloudError &) {});
    m_signedIn = false;
    m_signingIn = false;
    m_organizations.clear();
    m_enrollError.clear();
    emit changed();
}

QVariantMap CloudSync::unlink()
{
    if (!isLinked())
        return result(false, tr("Ce poste n'est relié à aucune organisation."));
    if (m_busy)
        return result(false, tr("Une synchronisation est en cours : réessayez dans un instant."));
    const QString label = m_link.keyLabel;
    const QString organization = m_link.organizationName;
    const int abandoned = m_store.pendingCount();
    // Les fichiers reçus qui attendaient leur contrôle de lecture ne sont dans aucune bibliothèque : ils partent avec le lien.
    const QList<SyncMediaState> waiting = m_store.mediaStates();
    if (!m_store.clearAll())
        return result(false, m_store.lastError());
    for (const SyncMediaState &media : waiting)
        discardPending(media);
    m_keys->remove(label);
    m_timer.stop();
    m_link = {};
    m_cache.clear();
    m_republish.clear();
    m_cycleError.clear();
    m_cycleErrorCode.clear();
    m_retryMs = 0;
    logInfo(kCategory, tr("Poste délié de « %1 » ; sa clé a été détruite.").arg(organization));
    emit changed();
    QString message = tr("Ce poste n'est plus relié à « %1 » et sa clé a été détruite. Vos services restent sur ce poste. "
                         "Pensez à révoquer ce poste dans Lyne Admin.").arg(organization);
    if (abandoned > 0)
        message += QLatin1Char(' ') + tr("%n publication(s) en attente n'a (n'ont) pas été envoyée(s).", nullptr, abandoned);
    return result(true, message);
}

// --- Publication ------------------------------------------------------------------------------

void CloudSync::queueOperation(const Service &service, const SyncServiceState &state, int baseRevision)
{
    Q_UNUSED(state);
    SyncOperation operation;
    operation.operationId = newId();
    operation.serviceId = service.id;
    operation.action = baseRevision > 0 ? QStringLiteral("revise") : QStringLiteral("create");
    operation.baseRevision = baseRevision;
    operation.title = service.name.left(200);
    const QJsonObject manifest = manifestOf(service);
    operation.manifest = CanonicalJson::serialize(manifest);
    operation.checksum = CanonicalJson::checksum(manifest);
    m_store.enqueue(operation);
}

QVariantMap CloudSync::publish(const QString &serviceId)
{
    if (!isLinked())
        return result(false, tr("Ce poste n'est relié à aucune organisation."));
    if (m_link.status == kRevoked)
        return result(false, tr("Ce poste a été révoqué : il ne peut plus publier."));
    const Service service = m_library->service(serviceId);
    if (service.id.isEmpty())
        return result(false, tr("Service introuvable."));

    SyncServiceState state = m_store.serviceState(serviceId);
    const QJsonObject manifest = manifestOf(service);
    const QByteArray canonical = CanonicalJson::serialize(manifest);
    const QString checksum = CanonicalJson::checksum(manifest);
    const SyncOperation waiting = m_store.pendingFor(serviceId);
    const QString effective = stateFor(state, waiting.isValid(), checksum);

    if (effective == kConflict)
        return result(false, tr("Ce service est en conflit avec le serveur : choisissez d'abord la version à garder."));
    if (effective == kUpdate)
        return result(false, tr("Une révision reçue attend d'être appliquée à ce service : appliquez-la d'abord."));
    if (canonical.size() > kManifestMaxBytes) {
        return result(false, tr("Ce service est trop volumineux pour être publié (%1 Ko, limite : 1024 Ko).")
                                 .arg(canonical.size() / 1024));
    }

    if (waiting.isValid()) {
        if (waiting.checksum == checksum)
            return result(true, tr("Cette version est déjà en attente d'envoi."));
        if (waiting.attempts == 0 && m_store.replaceUnsent(waiting.operationId, service.name.left(200), canonical, checksum)) {
            syncNow();
            return result(true, tr("La publication en attente a été remplacée par cette version."));
        }
        // L'envoi précédent est parti, son sort n'est pas encore connu : celle-ci suivra.
        m_republish.insert(serviceId);
        syncNow();
        return result(true, tr("Un envoi est en cours pour ce service : cette version partira aussitôt après."));
    }
    if (state.isValid() && state.state == kSynced && state.localChecksum == checksum)
        return result(false, tr("Rien n'a changé depuis la dernière publication."));

    if (state.isValid() && state.state == kRejected) {
        // Nouvelle tentative : le refus précédent n'a plus lieu d'être affiché.
        state.state = kSynced;
        state.message.clear();
        m_store.saveServiceState(state);
    }
    queueOperation(service, state, state.isValid() ? state.baseRevision : 0);
    logInfo(kCategory, tr("Publication mise en file : %1").arg(service.name));
    emit changed();
    syncNow();
    return result(true, tr("« %1 » est en file d'envoi.").arg(service.name));
}

// --- Cycle : envoi puis réception -----------------------------------------------------------

void CloudSync::syncNow()
{
    if (!isLinked() || m_link.status != kActive)
        return;
    if (m_busy) {
        m_again = true;
        return;
    }
    m_timer.stop();
    beginCycle();
}

void CloudSync::beginCycle()
{
    if (m_busy || !isLinked() || m_link.status != kActive)
        return;
    m_busy = true;
    m_again = false;
    m_received = 0;
    m_updated = 0;
    m_mediaSent = 0;
    m_mediaReceived = 0;
    m_activity.clear();
    emit changed();
    prepareMedia();
}

// --- Médias : dépôt avant publication -------------------------------------------------------------

// Vrai pour une erreur qui met fin au cycle (serveur injoignable, poste révoqué…) ; faux pour un
// refus qui ne concerne que le média en cours.
bool CloudSync::endsCycle(const CloudError &error) const
{
    static const QStringList general {
        QStringLiteral("installation_revoked"), QStringLiteral("installation_not_authenticated"), QStringLiteral("clock_skew"),
        QStringLiteral("replayed_request"), QStringLiteral("key_unavailable"), QStringLiteral("insecure_url"), QStringLiteral("bad_response"),
    };
    return error.isTransient() || general.contains(error.code);
}

void CloudSync::prepareMedia()
{
    // Les médias que citent les publications en attente partent AVANT elles : un poste qui reçoit
    // le service doit pouvoir trouver ses fichiers.
    m_uploadQueue.clear();
    const auto add = [this](const QStringList &ids) {
        for (const QString &id : ids) {
            if (!m_uploadQueue.contains(id))
                m_uploadQueue << id;
        }
    };
    QSet<QString> waiting;
    for (const SyncOperation &operation : m_store.pending()) {
        waiting.insert(operation.serviceId);
        add(mediaOf(Service::fromJson(QJsonDocument::fromJson(operation.manifest).object())));
    }
    // Et ceux d'un service déjà publié, tel qu'il est publié, que le serveur n'a pas reçus : fichier absent
    // du poste le jour de la publication (disque débranché), dépôt à reprendre. Rien de neuf ne part ainsi :
    // un service modifié depuis sa publication garde ses nouveaux fichiers jusqu'à ce que l'opérateur publie.
    // À l'antenne, cette reprise attend : seule une publication, geste de l'opérateur, fait alors partir des fichiers.
    if (m_onAir && m_onAir()) {
        uploadNext();
        return;
    }
    QHash<QString, ServiceSummary> summaries;
    for (const ServiceSummary &summary : m_library->services())
        summaries.insert(summary.id, summary);
    for (const SyncServiceState &state : m_store.serviceStates()) {
        const auto summary = summaries.constFind(state.serviceId);
        if (summary == summaries.constEnd() || state.baseRevision <= 0 || waiting.contains(state.serviceId))
            continue;
        const Cached entry = cached(*summary);
        if (stateFor(state, false, entry.checksum) == kSynced)
            add(entry.media);
    }
    uploadNext();
}

void CloudSync::uploadNext()
{
    while (!m_uploadQueue.isEmpty()) {
        const QString id = m_uploadQueue.takeFirst();
        const MediaAsset asset = m_library->mediaAsset(id);
        if (asset.id.isEmpty() || !asset.exists())
            continue;   // absent de ce poste : rien à envoyer, et rien n'est inventé
        const QFileInfo file(asset.path);
        const qint64 size = file.size();
        const QDateTime modified = file.lastModified().toUTC();
        const SyncMediaState known = m_store.mediaState(id);
        const bool sameFile = known.isValid() && known.size == size
            && known.modifiedAt.toMSecsSinceEpoch() == modified.toMSecsSinceEpoch();
        // Déjà sur le serveur, ou déjà refusé, pour CE fichier tel qu'il est : rien à refaire.
        if (sameFile && (known.state == kUploaded || known.state == kDownloaded || known.state == kDiffers || known.state == kRefused))
            continue;
        // Dépôt à reprendre, essayé il y a peu : pas à chaque cycle.
        if (known.state == QLatin1String("unknown") && known.nextAttemptAt.isValid() && known.nextAttemptAt > QDateTime::currentDateTimeUtc())
            continue;

        m_activity = tr("Préparation de « %1 »…").arg(asset.name);
        emit changed();
        // L'empreinte d'un gros fichier prend du temps : elle se calcule hors du fil de l'interface.
        auto *watcher = new QFutureWatcher<QString>(this);
        connect(watcher, &QFutureWatcher<QString>::finished, this, [this, watcher, asset, size, modified] {
            const QString sha256 = watcher->result();
            watcher->deleteLater();
            onMediaHashed(asset, size, modified, sha256);
        });
        watcher->setFuture(QtConcurrent::run(hashFile, asset.path));
        return;
    }
    m_activity.clear();
    flush();
}

void CloudSync::markUploaded(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256)
{
    SyncMediaState state = m_store.mediaState(asset.id);
    state.mediaId = asset.id;
    state.sha256 = sha256;
    state.size = size;
    state.modifiedAt = modified;
    state.state = kUploaded;
    state.message.clear();
    state.attempts = 0;
    state.nextAttemptAt = {};
    m_store.saveMediaState(state);
}

// Enregistre un refus propre à ce média et dit s'il faut continuer (vrai) ou si le cycle est clos (faux).
bool CloudSync::mediaRefused(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256, const CloudError &error)
{
    if (endsCycle(error)) {
        finishCycle(error);
        return false;
    }
    SyncMediaState state = m_store.mediaState(asset.id);
    state.mediaId = asset.id;
    state.sha256 = sha256;
    state.size = size;
    state.modifiedAt = modified;
    // Adresse expirée, contenu modifié pendant l'envoi : à retenter au prochain cycle.
    static const QStringList retriable { QStringLiteral("checksum_mismatch"), QStringLiteral("upload_missing"), QStringLiteral("upload_url_invalid"),
                                         QStringLiteral("upload_already_received") };
    if (retriable.contains(error.code)) {
        // Repris de lui-même plus tard : après une minute, puis en doublant jusqu'à une heure.
        state.state = QStringLiteral("unknown");
        state.modifiedAt = {};
        state.attempts += 1;
        state.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(qMin(60, 1 << qMin(state.attempts - 1, 6)) * 60);
    } else {
        state.state = error.code == QLatin1String("asset_content_differs") ? kDiffers : kRefused;
    }
    state.message = error.code == QLatin1String("asset_content_differs")
        ? tr("Ce média a déjà été publié avec un autre contenu, et un média publié ne change plus. Pour diffuser ce fichier-ci, importez-le comme un nouveau média.")
        : error.message;
    m_store.saveMediaState(state);
    logWarning(kCategory, tr("Média non envoyé (%1) : %2").arg(error.code, asset.name));
    if (state.state != QLatin1String("unknown")) {
        emit notice(QStringLiteral("warning"),
                    tr("« %1 » n'a pas été envoyé : %2 Le service est publié sans ce média.").arg(asset.name, state.message));
    }
    return true;
}

void CloudSync::onMediaHashed(const MediaAsset &asset, qint64 size, const QDateTime &modified, const QString &sha256)
{
    if (!m_busy)
        return;   // le cycle a pris fin entre-temps
    if (sha256.isEmpty()) {
        if (mediaRefused(asset, size, modified, sha256, { QStringLiteral("file_unreadable"), 0, tr("Le fichier n'a pas pu être lu sur ce poste.") }))
            uploadNext();
        return;
    }
    RemoteAsset remote;
    remote.id = asset.id;
    const QString suffix = QFileInfo(asset.path).suffix();
    remote.name = suffix.isEmpty() || asset.name.endsWith(QLatin1Char('.') + suffix, Qt::CaseInsensitive)
        ? asset.name : asset.name + QLatin1Char('.') + suffix;
    static const QStringList kinds { QStringLiteral("image"), QStringLiteral("video"), QStringLiteral("audio") };
    remote.kind = kinds.contains(asset.kind) ? asset.kind : QStringLiteral("other");
    remote.mime = QMimeDatabase().mimeTypeForFile(asset.path).name().toLower();
    static const QRegularExpression plainMime(QStringLiteral("^[a-z0-9.+-]+/[a-z0-9.+-]+$"));
    if (!plainMime.match(remote.mime).hasMatch())
        remote.mime = QStringLiteral("application/octet-stream");
    remote.size = size;
    remote.sha256 = sha256;
    remote.source = asset.provenance.source;
    remote.license = asset.provenance.license;
    remote.rightsStatus = asset.provenance.rightsStatus;

    m_backend->announceAsset(m_link, remote, [this, asset, size, modified, sha256, remote](const CloudError &error, const AssetAnnouncement &where) {
        if (!error.ok()) {
            if (mediaRefused(asset, size, modified, sha256, error))
                uploadNext();
            return;
        }
        if (where.present) {
            markUploaded(asset, size, modified, sha256);   // le serveur a déjà ce contenu : rien à envoyer
            uploadNext();
            return;
        }
        m_activity = tr("Envoi de « %1 » (%2)…").arg(asset.name, sizeText(size));
        emit changed();
        m_backend->uploadAsset(m_link, where, asset.path, remote.mime, [this, asset, size, modified, sha256](const CloudError &sendError) {
            if (!sendError.ok()) {
                if (mediaRefused(asset, size, modified, sha256, sendError))
                    uploadNext();
                return;
            }
            m_backend->completeAsset(m_link, asset.id, [this, asset, size, modified, sha256](const CloudError &checkError) {
                if (!checkError.ok()) {
                    if (mediaRefused(asset, size, modified, sha256, checkError))
                        uploadNext();
                    return;
                }
                markUploaded(asset, size, modified, sha256);
                ++m_mediaSent;
                logInfo(kCategory, tr("Média envoyé : %1 (%2).").arg(asset.name, sizeText(size)));
                uploadNext();
            });
        });
    });
}

void CloudSync::flush()
{
    const QList<SyncOperation> waiting = m_store.pending();
    if (waiting.isEmpty()) {
        pull();
        return;
    }
    QList<SyncOperation> batch;
    QStringList ids;
    qsizetype bytes = 0;
    for (const SyncOperation &operation : waiting) {
        if (!batch.isEmpty() && (batch.size() >= kBatchMaxOperations || bytes + operation.manifest.size() > kBatchMaxBytes))
            break;
        batch.append(operation);
        ids << operation.operationId;
        bytes += operation.manifest.size();
    }
    // Comptées comme parties AVANT l'envoi : si le poste s'arrête maintenant, elles ne seront plus remplacées.
    m_store.noteAttempt(ids, QDateTime::currentDateTimeUtc(), QString());

    m_backend->pushOperations(m_link, batch, [this, batch, ids](const CloudError &error, const QList<OperationResult> &results) {
        if (!error.ok()) {
            m_store.noteFailure(ids, error.message);
            finishCycle(error);
            return;
        }
        QHash<QString, OperationResult> answers;
        for (const OperationResult &answer : results)
            answers.insert(answer.operationId, answer);
        for (const SyncOperation &operation : batch) {
            const auto answer = answers.constFind(operation.operationId);
            if (answer != answers.constEnd())
                handleResult(operation, *answer);
        }
        // Au moins une opération du lot doit avoir quitté la file (une suite a pu y entrer entre-temps).
        QSet<QString> stillWaiting;
        for (const SyncOperation &operation : m_store.pending())
            stillWaiting.insert(operation.operationId);
        const bool progressed = std::any_of(ids.cbegin(), ids.cend(), [&](const QString &id) { return !stillWaiting.contains(id); });
        if (!progressed) {
            // Le serveur n'a statué sur rien : ne pas tourner en rond.
            finishCycle({ QStringLiteral("bad_response"), 0, tr("Le serveur n'a pas répondu aux publications envoyées.") });
            return;
        }
        emit changed();
        flush();  // le reste de la file, s'il y en a
    });
}

void CloudSync::handleResult(const SyncOperation &operation, const OperationResult &answer)
{
    const QString outcome = answer.effective();
    SyncServiceState state = m_store.serviceState(operation.serviceId);
    state.serviceId = operation.serviceId;

    if (outcome == QLatin1String("applied")) {
        state.baseRevision = answer.revision;
        state.baseChecksum = answer.checksum;
        state.localChecksum = operation.checksum;
        state.state = kSynced;
        clearRemote(state);
        m_store.saveServiceState(state);
        m_store.removeOperation(operation.operationId);
        logInfo(kCategory, tr("Publié : %1 (révision %2).").arg(operation.title).arg(answer.revision));
        emit notice(QStringLiteral("info"), tr("« %1 » est publié (révision %2).").arg(operation.title).arg(answer.revision));

        if (m_republish.remove(operation.serviceId)) {
            const Service current = m_library->service(operation.serviceId);
            if (!current.id.isEmpty() && checksumOf(current) != operation.checksum)
                queueOperation(current, state, state.baseRevision);
        }
        return;
    }

    if (outcome == kConflict) {
        // Le contenu local n'est pas touché ; la révision du serveur arrivera par le fil des changements.
        state.state = kConflict;
        state.remoteRevision = qMax(state.remoteRevision, answer.currentRevision);
        if (state.remoteChecksum.isEmpty() || state.remoteRevision == answer.currentRevision)
            state.remoteChecksum = answer.currentChecksum;
        state.message = tr("Le serveur a une révision plus récente (n° %1).").arg(answer.currentRevision);
        m_store.saveServiceState(state);
        m_store.removeOperation(operation.operationId);
        m_republish.remove(operation.serviceId);
        logWarning(kCategory, tr("Conflit : %1 a changé sur le serveur (révision %2). Rien n'a été écrasé.")
                                  .arg(operation.title).arg(answer.currentRevision));
        emit notice(QStringLiteral("warning"), tr("« %1 » a aussi changé sur le serveur : choisissez la version à garder.").arg(operation.title));
        return;
    }

    if (outcome == kRejected) {
        QString reason = answer.detail;
        if (answer.code == QLatin1String("identifier_unavailable")) {
            reason = tr("Ce service existe déjà ailleurs sur le serveur. Enregistrez-le sous un autre nom pour en publier une copie.");
        } else if (answer.code == QLatin1String("checksum_mismatch")) {
            reason = tr("Le serveur n'a pas reconnu le contenu envoyé (empreinte différente). Rien n'a été enregistré.");
        }
        state.state = kRejected;
        state.message = reason.isEmpty() ? tr("Le serveur a refusé cette publication (%1).").arg(answer.code) : reason;
        m_store.saveServiceState(state);
        m_store.removeOperation(operation.operationId);
        m_republish.remove(operation.serviceId);
        logWarning(kCategory, tr("Publication refusée (%1) : %2").arg(answer.code, operation.title));
        emit notice(QStringLiteral("warning"), tr("La publication de « %1 » a été refusée : %2").arg(operation.title, state.message));
        return;
    }
    // Issue inconnue de ce programme : l'opération reste dans la file, rien n'est supposé.
}

void CloudSync::pull()
{
    const qint64 from = m_link.cursor;
    m_backend->fetchChanges(m_link, from, kPageSize, [this, from](const CloudError &error, const ChangesPage &page) {
        if (!error.ok()) {
            finishCycle(error);
            return;
        }
        // Une page et son curseur d'un seul tenant : appliquée en entier, ou pas du tout.
        if (!m_store.begin()) {
            finishCycle({ QStringLiteral("local"), 0, m_store.lastError() });
            return;
        }
        bool ok = true;
        for (const RemoteChange &change : page.changes)
            ok = ok && applyChange(change);
        ok = ok && m_store.setCursor(page.nextCursor);
        if (!ok) {
            const QString detail = m_store.lastError().isEmpty() ? m_library->lastError() : m_store.lastError();
            m_store.rollback();
            m_cache.clear();
            finishCycle({ QStringLiteral("local"), 0, tr("Les changements reçus n'ont pas pu être enregistrés : %1").arg(detail) });
            return;
        }
        if (!m_store.commit()) {
            finishCycle({ QStringLiteral("local"), 0, m_store.lastError() });
            return;
        }
        m_link.cursor = page.nextCursor;
        emit changed();
        if (page.hasMore && page.nextCursor > from)
            pull();
        else
            fetchMedia();
    });
}

// --- Médias : reprise après réception ---------------------------------------------------------------

void CloudSync::discardPending(const SyncMediaState &media)
{
    if (media.state != kReceived || media.pendingPath.isEmpty())
        return;
    // Seulement un fichier que ce moteur a rangé lui-même dans le dossier des médias, et qu'aucune fiche ne cite.
    const QString folder = QDir(m_library->mediaDirectory()).absolutePath();
    const QFileInfo file(media.pendingPath);
    if (file.absolutePath() != folder || !m_library->mediaAsset(media.mediaId).id.isEmpty())
        return;
    QFile::remove(file.absoluteFilePath());
}

void CloudSync::fetchMedia()
{
    // Les médias que citent les services suivis et que ce poste n'a pas. Un média déjà dans la
    // bibliothèque n'est jamais remplacé : si son fichier manque, c'est à l'opérateur de le relier.
    m_downloadQueue.clear();
    // À l'antenne, aucun transfert automatique : la liaison, le disque et le décodeur restent au direct.
    // Les services, légers, continuent d'arriver ; leurs fichiers suivent une fois l'antenne rendue.
    if (m_onAir && m_onAir()) {
        downloadNext();
        return;
    }
    const QDateTime now = QDateTime::currentDateTimeUtc();
    QHash<QString, ServiceSummary> summaries;
    for (const ServiceSummary &summary : m_library->services())
        summaries.insert(summary.id, summary);
    QSet<QString> cited;
    for (const SyncServiceState &state : m_store.serviceStates()) {
        const auto summary = summaries.constFind(state.serviceId);
        if (state.state == kIgnored || summary == summaries.constEnd())
            continue;
        // La liste des médias d'un service est gardée par révision locale : pas de relecture à chaque cycle.
        for (const QString &id : cached(*summary).media) {
            cited.insert(id);
            if (m_downloadQueue.contains(id) || !m_library->mediaAsset(id).id.isEmpty())
                continue;
            const SyncMediaState media = m_store.mediaState(id);
            if (media.isValid() && media.state != kReceived && media.nextAttemptAt.isValid() && media.nextAttemptAt > now)
                continue;   // essayé il y a peu : on n'interroge pas le serveur à chaque cycle
            m_downloadQueue << id;
        }
    }
    // Un fichier reçu qui attendait son contrôle, pour un service qui n'est plus suivi : il ne sert plus à rien.
    for (const SyncMediaState &media : m_store.mediaStates()) {
        if (media.state == kReceived && !cited.contains(media.mediaId)) {
            discardPending(media);
            m_store.removeMediaState(media.mediaId);
        }
    }
    downloadNext();
}

void CloudSync::postponeMedia(const QString &mediaId, const QString &message)
{
    SyncMediaState state = m_store.mediaState(mediaId);
    state.mediaId = mediaId;
    state.state = kAbsent;
    state.message = message;
    state.pendingPath.clear();
    state.attempts += 1;
    // Une minute, puis en doublant jusqu'à une heure.
    const int minutes = qMin(60, 1 << qMin(state.attempts - 1, 6));
    state.nextAttemptAt = QDateTime::currentDateTimeUtc().addSecs(minutes * 60);
    m_store.saveMediaState(state);
}

void CloudSync::downloadNext()
{
    if (m_downloadQueue.isEmpty()) {
        m_activity.clear();
        finishCycle({});
        return;
    }
    const QString id = m_downloadQueue.takeFirst();
    m_backend->fetchAssetInfo(m_link, id, [this, id](const CloudError &error, const RemoteAsset &info) {
        if (!error.ok()) {
            if (endsCycle(error)) {
                finishCycle(error);
                return;
            }
            postponeMedia(id, error.code == QLatin1String("asset_not_ready")
                ? tr("Le poste d'origine n'a pas fini de l'envoyer.") : tr("Pas encore sur le serveur."));
            downloadNext();
            return;
        }

        // Déjà reçu et intègre, en attente du seul contrôle de lecture : pas de nouvelle réception.
        const SyncMediaState known = m_store.mediaState(id);
        if (known.state == kReceived && known.sha256 == info.sha256 && QFile::exists(known.pendingPath)) {
            verifyReceived(info, known.pendingPath);
            return;
        }

        const QDir mediaDir(m_library->mediaDirectory());
        const QString reception = mediaDir.filePath(QStringLiteral(".reception"));
        QDir().mkpath(reception);
        const QStorageInfo storage(mediaDir.absolutePath());
        if (storage.isValid() && storage.bytesAvailable() >= 0 && storage.bytesAvailable() < info.size + kFreeSpaceMargin) {
            const QString message = tr("Espace disque insuffisant pour recevoir « %1 » (%2).").arg(info.name, sizeText(info.size));
            postponeMedia(id, message);
            logWarning(kCategory, message);
            emit notice(QStringLiteral("warning"), message);
            downloadNext();
            return;
        }

        const QString partial = QDir(reception).filePath(id + QStringLiteral(".partiel"));
        m_activity = tr("Réception de « %1 » (%2)…").arg(info.name, sizeText(info.size));
        emit changed();
        m_backend->downloadAsset(m_link, id, partial, info.size, [this, id, info, partial, mediaDir](const CloudError &failure, qint64 bytes, const QString &sha256) {
            if (!failure.ok()) {
                QFile::remove(partial);
                if (endsCycle(failure)) {
                    finishCycle(failure);
                    return;
                }
                postponeMedia(id, failure.message);
                downloadNext();
                return;
            }
            if (bytes != info.size || sha256 != info.sha256) {
                // Incomplet ou altéré : écarté. Rien de douteux n'entre dans la bibliothèque.
                QFile::remove(partial);
                postponeMedia(id, tr("Le contenu reçu ne correspondait pas à celui annoncé par le serveur : il a été écarté."));
                logWarning(kCategory, tr("Média reçu incomplet ou altéré, écarté : %1").arg(info.name));
                downloadNext();
                return;
            }
            // Nom lisible, rendu unique sans jamais écraser un fichier du poste.
            const QString wanted = safeFileName(info.name);
            QString target = mediaDir.filePath(wanted);
            for (int counter = 2; QFile::exists(target); ++counter)
                target = mediaDir.filePath(QStringLiteral("%1-%2.%3").arg(QFileInfo(wanted).completeBaseName()).arg(counter).arg(QFileInfo(wanted).suffix()));
            if (!QFile::rename(partial, target)) {
                QFile::remove(partial);
                postponeMedia(id, tr("Le fichier reçu n'a pas pu être rangé dans la bibliothèque."));
                downloadNext();
                return;
            }
            verifyReceived(info, target);
        });
    });
}

void CloudSync::verifyReceived(const RemoteAsset &info, const QString &path)
{
    const auto keepForLater = [this, info, path] {
        // Écran en veille : le système ne livre aucune image vidéo. Le fichier, intègre, attend son contrôle.
        SyncMediaState state = m_store.mediaState(info.id);
        state.mediaId = info.id;
        state.sha256 = info.sha256;
        state.size = info.size;
        state.state = kReceived;
        state.pendingPath = path;
        state.message = tr("Reçu ; le contrôle de lecture attend que l'écran soit allumé.");
        state.nextAttemptAt = {};
        m_store.saveMediaState(state);
    };
    const bool video = info.kind == QLatin1String("video");
    if (video && m_displayAsleep && m_displayAsleep()) {
        keepForLater();
        downloadNext();
        return;
    }

    m_activity = tr("Contrôle de lecture de « %1 »…").arg(info.name);
    emit changed();
    m_verify(path, [this, info, path, video, keepForLater](const MediaProbeResult &result) {
        if (!m_busy)
            return;
        if (!result.ok) {
            if (video && m_displayAsleep && m_displayAsleep()) {
                keepForLater();
                downloadNext();
                return;
            }
            // Ce poste ne sait pas le lire : comme à l'import, il n'entre pas dans la bibliothèque.
            QFile::remove(path);
            SyncMediaState state = m_store.mediaState(info.id);
            state.mediaId = info.id;
            state.sha256 = info.sha256;
            state.size = info.size;
            state.state = kUnreadable;
            state.pendingPath.clear();
            state.message = result.error;
            state.attempts += 1;
            state.nextAttemptAt = QDateTime::currentDateTimeUtc().addDays(30);   // un média publié ne change plus : inutile d'insister
            m_store.saveMediaState(state);
            logWarning(kCategory, tr("Média reçu mais illisible sur ce poste : %1 — %2").arg(info.name, result.error));
            emit notice(QStringLiteral("warning"), tr("« %1 » a été reçu mais ce poste ne sait pas le lire : %2").arg(info.name, result.error));
            downloadNext();
            return;
        }

        MediaAsset asset;
        asset.id = info.id;                       // le même identifiant que sur le poste d'origine : les services le citent
        asset.name = QFileInfo(info.name).completeBaseName();
        asset.kind = result.kind.isEmpty() ? info.kind : result.kind;
        asset.path = path;
        asset.managed = true;
        asset.size = QFileInfo(path).size();
        asset.durationMs = result.durationMs;
        asset.width = result.resolution.width();
        asset.height = result.resolution.height();
        asset.videoCodec = result.videoCodec;
        asset.audioCodec = result.audioCodec;
        asset.provenance.source = info.source;
        asset.provenance.license = info.license;
        asset.provenance.rightsStatus = info.rightsStatus.isEmpty() ? QStringLiteral("unknown") : info.rightsStatus;
        if (!m_library->saveMedia(asset)) {
            QFile::remove(path);
            postponeMedia(info.id, m_library->lastError());
            downloadNext();
            return;
        }
        SyncMediaState state = m_store.mediaState(info.id);
        state.mediaId = info.id;
        state.sha256 = info.sha256;
        state.size = asset.size;
        state.modifiedAt = QFileInfo(path).lastModified().toUTC();
        state.state = kDownloaded;
        state.pendingPath.clear();
        state.message.clear();
        state.attempts = 0;
        state.nextAttemptAt = {};
        m_store.saveMediaState(state);
        ++m_mediaReceived;
        logInfo(kCategory, tr("Média reçu de Lyne Admin : %1 (%2).").arg(info.name, sizeText(info.size)));
        downloadNext();
    });
}

bool CloudSync::applyChange(const RemoteChange &change)
{
    if (change.resource != QLatin1String("show") || !change.hasManifest || change.revision < 1)
        return true;  // médias et services encore vides : rien à ranger sur ce poste
    const QString id = change.resourceId;
    SyncServiceState state = m_store.serviceState(id);
    if (state.isValid() && (state.state == kIgnored || change.revision <= state.baseRevision))
        return true;  // supprimé de ce poste, ou révision déjà connue (nos propres publications)

    // Une publication peut avoir été mise en file pendant ce cycle : elle n'est alors jamais partie.
    const SyncOperation waiting = m_store.pendingFor(id);

    Service incoming = Service::fromJson(change.manifest);
    incoming.id = id;
    if (incoming.name.trimmed().isEmpty())
        incoming.name = change.title.trimmed().isEmpty() ? tr("Service reçu") : change.title;
    incoming.status = QStringLiteral("preparation");
    const QByteArray remoteManifest = CanonicalJson::serialize(manifestOf(incoming));

    const Service local = m_library->service(id);
    if (local.id.isEmpty()) {
        if (state.isValid())
            return true;  // suivi mais absent : la suppression locale sera constatée, on ne le fait pas revenir
        if (!m_library->saveService(incoming))
            return false;
        state.serviceId = id;
        state.baseRevision = change.revision;
        state.baseChecksum = change.checksum;
        state.localChecksum = checksumOf(incoming);
        state.state = kSynced;
        ++m_received;
        logInfo(kCategory, tr("Service reçu de Lyne Admin : %1 (révision %2).").arg(incoming.name).arg(change.revision));
        return m_store.saveServiceState(state);
    }

    const QString localChecksum = checksumOf(local);
    state.serviceId = id;
    if (CanonicalJson::checksum(manifestOf(incoming)) == localChecksum) {
        // Même contenu des deux côtés : il suffit d'en prendre acte.
        state.baseRevision = change.revision;
        state.baseChecksum = change.checksum;
        state.localChecksum = localChecksum;
        state.state = kSynced;
        clearRemote(state);
        if (waiting.isValid() && waiting.attempts == 0)
            m_store.removeOperation(waiting.operationId);
        return m_store.saveServiceState(state);
    }

    const bool known = !state.baseChecksum.isEmpty() || state.baseRevision > 0;
    const bool locallyModified = !known || localChecksum != state.localChecksum || waiting.isValid();
    const bool open = m_document && m_document->isOpen() && m_document->service().id == id;

    if (!locallyModified && !open) {
        // Le contenu local est celui de la révision de base, gardée par le serveur : le remplacer ne perd rien.
        incoming.status = local.status;
        if (!m_library->saveService(incoming))
            return false;
        state.baseRevision = change.revision;
        state.baseChecksum = change.checksum;
        state.localChecksum = checksumOf(incoming);
        state.state = kSynced;
        clearRemote(state);
        ++m_updated;
        logInfo(kCategory, tr("Service mis à jour depuis Lyne Admin : %1 (révision %2).").arg(incoming.name).arg(change.revision));
        return m_store.saveServiceState(state);
    }

    // Service ouvert, ou modifié sur ce poste : la révision reçue est gardée à côté, l'opérateur décidera.
    state.state = locallyModified ? kConflict : kUpdate;
    state.remoteRevision = change.revision;
    state.remoteChecksum = change.checksum;
    state.remoteTitle = incoming.name;
    state.remoteManifest = remoteManifest;
    state.message = locallyModified ? tr("Le serveur a une révision plus récente (n° %1).").arg(change.revision) : QString();
    if (waiting.isValid() && waiting.attempts == 0)
        m_store.removeOperation(waiting.operationId);  // jamais partie, et désormais sans objet
    if (locallyModified) {
        logWarning(kCategory, tr("Conflit : %1 a changé sur ce poste et sur le serveur (révision %2). Rien n'a été écrasé.")
                                  .arg(local.name).arg(change.revision));
    } else {
        logInfo(kCategory, tr("Révision %1 reçue pour le service ouvert « %2 » : elle attend votre accord.")
                               .arg(change.revision).arg(local.name));
    }
    return m_store.saveServiceState(state);
}

void CloudSync::finishCycle(const CloudError &error)
{
    m_busy = false;
    m_activity.clear();
    m_uploadQueue.clear();
    m_downloadQueue.clear();
    int next = m_normalMs;
    const QDateTime now = QDateTime::currentDateTimeUtc();
    if (error.ok()) {
        m_cycleError.clear();
        m_cycleErrorCode.clear();
        m_retryMs = 0;
        m_store.noteSync(now, QString());
        if (m_received > 0)
            emit notice(QStringLiteral("info"), tr("%n service(s) reçu(s) de Lyne Admin.", nullptr, m_received));
        if (m_updated > 0)
            emit notice(QStringLiteral("info"), tr("%n service(s) mis à jour depuis Lyne Admin.", nullptr, m_updated));
        if (m_mediaReceived > 0)
            emit notice(QStringLiteral("info"), tr("%n média(s) reçu(s) de Lyne Admin.", nullptr, m_mediaReceived));
    } else {
        const bool firstFailure = m_cycleErrorCode != error.code;
        m_cycleError = error.message;
        m_cycleErrorCode = error.code;
        m_store.noteSync(now, error.message);
        if (error.code == QLatin1String("installation_revoked")) {
            m_store.setLinkStatus(kRevoked, error.message);
            logWarning(kCategory, tr("Ce poste a été révoqué par son organisation : la synchronisation s'arrête."));
            emit notice(QStringLiteral("warning"), tr("Ce poste a été révoqué par son organisation : il ne se synchronise plus."));
        } else if (error.isTransient()) {
            m_retryMs = m_retryMs > 0 ? qMin(m_retryMs * 2, m_maxRetryMs) : m_firstRetryMs;
            next = m_retryMs;
            if (firstFailure)
                logWarning(kCategory, tr("Serveur injoignable : le poste continue seul, nouvel essai plus tard."));
        } else if (firstFailure) {
            logWarning(kCategory, tr("Synchronisation impossible (%1) : %2").arg(error.code, error.message));
            emit notice(QStringLiteral("warning"), tr("Synchronisation impossible : %1").arg(error.message));
        }
    }
    m_link = m_store.link();
    reconcileDeletedServices();
    emit changed();
    emit cycleFinished(error.ok());
    if (m_again) {
        m_again = false;
        QTimer::singleShot(0, this, &CloudSync::beginCycle);
        return;
    }
    schedule(next);
}

// --- Décisions de l'opérateur --------------------------------------------------------------------

bool CloudSync::replaceLocal(const Service &local, const SyncServiceState &received, QString *error)
{
    Service incoming = Service::fromJson(QJsonDocument::fromJson(received.remoteManifest).object());
    incoming.id = local.id;
    if (incoming.name.trimmed().isEmpty())
        incoming.name = received.remoteTitle.isEmpty() ? local.name : received.remoteTitle;

    Service saved;
    const bool open = m_document && m_document->isOpen() && m_document->service().id == local.id;
    if (open) {
        if (m_onAir && m_onAir()) {
            *error = tr("Ce service est à l'antenne : appliquez la version reçue après le direct.");
            return false;
        }
        if (!m_document->replaceContent(incoming, tr("appliquer la révision %1 reçue de Lyne Admin").arg(received.remoteRevision))) {
            *error = m_document->lastError();
            return false;
        }
        saved = m_document->service();
    } else {
        incoming.status = local.status;
        if (!m_library->saveService(incoming)) {
            *error = m_library->lastError();
            return false;
        }
        saved = incoming;
    }

    SyncServiceState state = received;
    state.baseRevision = received.remoteRevision;
    state.baseChecksum = received.remoteChecksum;
    state.localChecksum = checksumOf(saved);
    state.state = kSynced;
    clearRemote(state);
    m_store.saveServiceState(state);
    return true;
}

QVariantMap CloudSync::applyUpdate(const QString &serviceId)
{
    const Service local = m_library->service(serviceId);
    const SyncServiceState state = m_store.serviceState(serviceId);
    if (local.id.isEmpty() || !state.isValid()
        || stateFor(state, m_store.pendingFor(serviceId).isValid(), checksumOf(local)) != kUpdate)
        return result(false, tr("Aucune révision reçue n'attend d'être appliquée à ce service."));
    QString error;
    if (!replaceLocal(local, state, &error))
        return result(false, error);
    logInfo(kCategory, tr("Révision %1 appliquée à « %2 ».").arg(state.remoteRevision).arg(local.name));
    emit changed();
    return result(true, tr("La révision %1 est appliquée. Vous pouvez l'annuler (Annuler) si le service est ouvert.").arg(state.remoteRevision));
}

QVariantMap CloudSync::takeTheirs(const QString &serviceId)
{
    const Service local = m_library->service(serviceId);
    const SyncServiceState state = m_store.serviceState(serviceId);
    if (local.id.isEmpty() || !state.isValid()
        || stateFor(state, m_store.pendingFor(serviceId).isValid(), checksumOf(local)) != kConflict)
        return result(false, tr("Ce service n'est pas en conflit."));
    if (state.remoteManifest.isEmpty())
        return result(false, tr("Le contenu de la révision du serveur n'est pas encore arrivé : synchronisez, puis réessayez."));
    const bool open = m_document && m_document->isOpen() && m_document->service().id == serviceId;
    if (open && m_onAir && m_onAir())
        return result(false, tr("Ce service est à l'antenne : choisissez après le direct."));

    // Rien n'est perdu : la version de ce poste est d'abord gardée comme un service à part.
    Service copy = local;
    copy.id = newId();
    copy.name = tr("%1 (ma version du %2)").arg(local.name, QLocale().toString(QDateTime::currentDateTime(), QStringLiteral("d MMM HH:mm")));
    copy.status = QStringLiteral("preparation");
    if (!m_library->saveService(copy))
        return result(false, tr("Votre version n'a pas pu être mise de côté : %1. Rien n'a été changé.").arg(m_library->lastError()));

    QString error;
    if (!replaceLocal(local, state, &error)) {
        m_library->deleteService(copy.id);
        return result(false, error);
    }
    m_store.removeOperationsFor(serviceId);
    m_republish.remove(serviceId);
    logInfo(kCategory, tr("Conflit réglé : révision %1 du serveur gardée pour « %2 » ; la version du poste est conservée en copie.")
                           .arg(state.remoteRevision).arg(local.name));
    emit changed();
    return result(true, tr("La version du serveur est en place. La vôtre est conservée sous « %1 ».").arg(copy.name));
}

QVariantMap CloudSync::keepMine(const QString &serviceId)
{
    if (m_link.status == kRevoked)
        return result(false, tr("Ce poste a été révoqué : il ne peut plus publier."));
    const Service local = m_library->service(serviceId);
    SyncServiceState state = m_store.serviceState(serviceId);
    if (local.id.isEmpty() || !state.isValid()
        || stateFor(state, m_store.pendingFor(serviceId).isValid(), checksumOf(local)) != kConflict)
        return result(false, tr("Ce service n'est pas en conflit."));
    if (state.remoteRevision < 1)
        return result(false, tr("La révision du serveur n'est pas encore connue : synchronisez, puis réessayez."));
    if (CanonicalJson::serialize(manifestOf(local)).size() > kManifestMaxBytes)
        return result(false, tr("Ce service est trop volumineux pour être publié (limite : 1024 Ko)."));

    // Ma version devient une nouvelle révision AU-DESSUS de celle du serveur, qui reste dans son historique.
    const int base = state.remoteRevision;
    m_store.removeOperationsFor(serviceId);
    m_republish.remove(serviceId);
    state.baseRevision = base;
    state.baseChecksum = state.remoteChecksum;
    state.state = kSynced;
    clearRemote(state);
    m_store.saveServiceState(state);
    queueOperation(local, state, base);
    logInfo(kCategory, tr("Conflit réglé : la version de ce poste sera publiée au-dessus de la révision %1 pour « %2 ».").arg(base).arg(local.name));
    emit changed();
    syncNow();
    return result(true, tr("Votre version est en file d'envoi, au-dessus de la révision %1 du serveur.").arg(base));
}

QVariantMap CloudSync::dismissRejection(const QString &serviceId)
{
    SyncServiceState state = m_store.serviceState(serviceId);
    if (!state.isValid() || state.state != kRejected)
        return result(false, tr("Aucun refus à effacer pour ce service."));
    if (state.baseRevision == 0 && state.baseChecksum.isEmpty()) {
        m_store.removeServiceState(serviceId);  // jamais publié : il redevient un service du poste seulement
    } else {
        state.state = kSynced;
        state.message.clear();
        m_store.saveServiceState(state);
    }
    emit changed();
    return result(true, QString());
}

} // namespace lyne
