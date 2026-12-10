#pragma once

#include <QDateTime>
#include <QList>
#include <QSslCertificate>
#include <QSslCipher>
#include <QSslConfiguration>
#include <QSslKey>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace lyne {

// Identité TLS du poste pour la liaison locale chiffrée : la chaîne de
// certificats et la clé privée fournies par l'organisation, et le nom d'hôte
// que les télécommandes utiliseront.
//
// Règles (docs/decisions/0001-transport-liaison-locale.md) :
//  - jamais de certificat auto-signé, jamais de consigne « ignorer
//    l'avertissement » ;
//  - le nom d'hôte doit figurer dans le certificat ;
//  - un certificat expiré ou pas encore valable est refusé ;
//  - sans identité valide, l'ouverture au réseau local est indisponible : il
//    n'y a aucun repli vers une liaison en clair.
// La clé privée n'est jamais copiée, journalisée ni enregistrée : seul le
// chemin de son fichier est retenu dans les réglages.
struct TlsIdentity {
    QList<QSslCertificate> chain;  // certificat du poste en tête, puis les intermédiaires
    QSslKey privateKey;
    QString hostName;

    bool isValid() const { return !chain.isEmpty() && !privateKey.isNull() && !hostName.isEmpty(); }
    QSslCertificate leaf() const { return chain.isEmpty() ? QSslCertificate() : chain.constFirst(); }

    // TLS 1.2 au minimum, suites à confidentialité persistante et chiffrement authentifié.
    QSslConfiguration serverConfiguration() const;

    // Ce que l'interface montre : sujet, émetteur, validité, noms couverts. Jamais la clé.
    QVariantMap description(const QDateTime &now = QDateTime::currentDateTimeUtc()) const;
};

struct TlsLoadResult {
    TlsIdentity identity;
    QString error;         // vide si l'identité est utilisable
    QStringList warnings;  // points à corriger sans urgence (échéance proche, fichier trop lisible)

    bool ok() const { return error.isEmpty() && identity.isValid(); }
};

namespace Tls {

constexpr int kExpiryWarningDays = 15;

TlsLoadResult loadIdentity(const QString &certificatePath, const QString &keyPath, const QString &hostName,
                           const QDateTime &now = QDateTime::currentDateTimeUtc());

// Nom DNS acceptable pour le poste (pas une adresse IP, pas de joker).
bool isValidHostName(const QString &hostName);

// Correspondance d'un nom de certificat, joker « *.domaine » compris (un seul niveau).
bool nameMatches(const QString &pattern, const QString &hostName);
bool certificateCoversHost(const QSslCertificate &certificate, const QString &hostName);

QList<QSslCipher> strongCiphers();

// Essai réel : ce poste se connecte à son propre serveur comme le ferait un
// navigateur, avec vérification complète (chaîne, nom, dates). Renvoie une
// chaîne vide si la poignée de main aboutit, sinon le motif. C'est là que se
// détectent une clé qui ne correspond pas au certificat ou une autorité que
// ce poste ne reconnaît pas. `extraTrustAnchors` ne sert qu'aux essais, pour
// une autorité de test : aucun réglage du produit ne l'alimente.
QString selfCheck(const TlsIdentity &identity, quint16 port, const QList<QSslCertificate> &extraTrustAnchors = {},
                  int timeoutMs = 4000);

} // namespace Tls

} // namespace lyne
