#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace lyne {

class Database;

// Télécommande autorisée sur ce poste. L'autorisation survit aux
// redémarrages jusqu'à sa révocation. Seule la clé PUBLIQUE de l'appareil
// est conservée : sa clé privée ne quitte jamais l'appareil.
struct PairedDevice {
    QString id;
    QString installationId;
    QString name;
    QString platform;
    QString publicKey;        // point P-256 non compressé (X9.63), en base64url
    QString keyFingerprint;   // SHA-256 de la clé publique, en hexadécimal
    QString role;             // operator | assistant | viewer
    QStringList scopes;       // capacités accordées
    QString status;           // active | revoked
    QDateTime pairedAt;
    QDateTime lastSeenAt;
    QDateTime revokedAt;
    int authEpoch = 1;        // augmente à chaque révocation

    bool isValid() const { return !id.isEmpty(); }
    bool isActive() const { return status == QLatin1String("active"); }
};

// Jumelage proposé par le poste (QR code ou code court), à usage unique.
// Le secret et le code ne sont conservés que sous forme d'empreinte.
struct PendingPairing {
    QString id;
    QString secretHash;
    QString codeHash;
    QString requestedName;
    QString requestedPlatform;
    QString requestedPublicKey;
    QDateTime createdAt;
    QDateTime expiresAt;
    int attemptCount = 0;
    QString status;  // pending | awaiting_approval | approved | refused | expired | locked | superseded

    bool isValid() const { return !id.isEmpty(); }
};

struct ControlAuditEvent {
    qint64 id = 0;
    QString deviceId;
    QString eventType;
    QString commandId;
    QString outcome;
    QDateTime createdAt;
    QJsonObject metadata;
};

// Accès aux tables des télécommandes de la base locale (schéma version 2).
// Aucune méthode n'écrit de secret : les métadonnées du journal sont
// expurgées avant écriture.
class RemoteDeviceStore
{
public:
    explicit RemoteDeviceStore(Database *database);

    QString lastError() const { return m_lastError; }

    // --- Jumelages en attente ------------------------------------------------
    bool insertPending(const PendingPairing &pending);
    PendingPairing pending(const QString &id) const;
    bool setPendingRequest(const QString &id, const QString &name, const QString &platform, const QString &publicKey);
    bool setPendingStatus(const QString &id, const QString &status);
    int incrementPendingAttempts(const QString &id);  // nouveau compteur, ou -1
    // Marque « expired » les jumelages encore ouverts dont l'échéance est passée.
    int expirePendings(const QDateTime &now);
    // Supprime les jumelages clos créés avant la date donnée.
    int purgePendings(const QDateTime &createdBefore);

    // --- Appareils jumelés ------------------------------------------------------
    bool insertDevice(const PairedDevice &device);
    QList<PairedDevice> devices(const QString &installationId, bool includeRevoked = true) const;
    PairedDevice device(const QString &id) const;
    PairedDevice deviceByFingerprint(const QString &installationId, const QString &fingerprint) const;
    bool renameDevice(const QString &id, const QString &name);
    bool setDeviceRole(const QString &id, const QString &role, const QStringList &scopes);
    // Révocation logique : l'appareil reste au journal mais ne peut plus s'authentifier.
    bool revokeDevice(const QString &id, const QDateTime &now);
    bool touchDevice(const QString &id, const QDateTime &now);
    int purgeRevokedDevices(const QString &installationId);

    // --- Sessions (métadonnées, sans secret) -------------------------------------
    bool openSession(const QString &sessionId, const QString &deviceId, const QDateTime &now);
    bool closeSession(const QString &sessionId, const QDateTime &now, const QString &reason);
    // Sessions restées ouvertes après un arrêt brutal du poste.
    int closeDanglingSessions(const QDateTime &now, const QString &reason);
    int openSessionCount() const;

    // --- Journal de contrôle, en ajout seul -----------------------------------------
    bool appendAudit(const QString &deviceId, const QString &eventType, const QString &outcome,
                     const QJsonObject &metadata = {}, const QString &commandId = {});
    QList<ControlAuditEvent> auditEvents(int limit = 200, const QString &deviceId = {}) const;
    // Issue déjà consignée pour une commande, ou chaîne vide si elle est inconnue.
    QString commandOutcome(const QString &commandId) const;

    // Retire d'un objet les champs qui pourraient porter un secret.
    static QJsonObject sanitized(const QJsonObject &metadata);
    static QString fingerprint(const QByteArray &publicKey);

private:
    bool fail(const QString &what, const QString &detail) const;

    Database *m_database = nullptr;
    mutable QString m_lastError;
};

} // namespace lyne
