#include "control/TlsIdentity.h"

#include <QCoreApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QRegularExpression>
#include <QSet>
#include <QSslError>
#include <QSslSocket>
#include <QTimer>

namespace lyne {

namespace {

constexpr qint64 kMaxPemBytes = 256 * 1024;

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Tls", text);
}

QByteArray readSmallFile(const QString &path, QString *error)
{
    QFile file(path);
    if (path.isEmpty() || !file.exists()) {
        *error = tr("fichier introuvable : %1").arg(path.isEmpty() ? tr("(aucun chemin)") : path);
        return {};
    }
    if (file.size() > kMaxPemBytes) {
        *error = tr("fichier trop volumineux pour un certificat ou une clé : %1").arg(path);
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        *error = tr("fichier illisible : %1").arg(path);
        return {};
    }
    return file.readAll();
}

// Certificat émis par lui-même : même nom d'émetteur et de sujet. Plus large
// que QSslCertificate::isSelfSigned(), qui ne reconnaît pas un certificat
// auto-émis dépourvu du droit de signer des certificats.
bool isSelfIssued(const QSslCertificate &certificate)
{
    if (certificate.isSelfSigned())
        return true;
    const QList<QByteArray> subject = certificate.subjectInfoAttributes();
    const QList<QByteArray> issuer = certificate.issuerInfoAttributes();
    if (subject.isEmpty() || QSet<QByteArray>(subject.cbegin(), subject.cend()) != QSet<QByteArray>(issuer.cbegin(), issuer.cend()))
        return false;
    for (const QByteArray &attribute : subject) {
        if (certificate.subjectInfo(attribute) != certificate.issuerInfo(attribute))
            return false;
    }
    return true;
}

} // namespace

// --- Noms ---------------------------------------------------------------------

bool Tls::isValidHostName(const QString &hostName)
{
    if (hostName.isEmpty() || hostName.size() > 253 || hostName.contains(QLatin1Char('*')))
        return false;
    QHostAddress address;
    if (address.setAddress(hostName))
        return false;  // une adresse IP n'est pas un nom : aucune autorité reconnue n'en certifie sur un réseau privé
    static const QRegularExpression label(QStringLiteral("^[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?$"));
    const QStringList labels = hostName.split(QLatin1Char('.'));
    for (const QString &part : labels) {
        if (!label.match(part).hasMatch())
            return false;
    }
    return true;
}

bool Tls::nameMatches(const QString &pattern, const QString &hostName)
{
    const QString name = hostName.toLower();
    const QString wanted = pattern.toLower();
    if (wanted.isEmpty() || name.isEmpty())
        return false;
    if (!wanted.contains(QLatin1Char('*')))
        return wanted == name;
    // Seule forme admise : « *.domaine », pour exactement un niveau de nom.
    if (!wanted.startsWith(QLatin1String("*.")) || wanted.indexOf(QLatin1Char('*'), 1) >= 0)
        return false;
    const QString suffix = wanted.mid(1);  // « .domaine »
    if (suffix.count(QLatin1Char('.')) < 2 || !name.endsWith(suffix))
        return false;
    const QString first = name.left(name.size() - suffix.size());
    return !first.isEmpty() && !first.contains(QLatin1Char('.'));
}

bool Tls::certificateCoversHost(const QSslCertificate &certificate, const QString &hostName)
{
    // Comme les navigateurs actuels : seuls les noms alternatifs comptent, pas le nom commun.
    const QStringList names = certificate.subjectAlternativeNames().values(QSsl::DnsEntry);
    for (const QString &name : names) {
        if (nameMatches(name, hostName))
            return true;
    }
    return false;
}

QList<QSslCipher> Tls::strongCiphers()
{
    QList<QSslCipher> strong;
    const QList<QSslCipher> supported = QSslConfiguration::supportedCiphers();
    for (const QSslCipher &cipher : supported) {
        const QString name = cipher.name();
        const bool authenticated = name.contains(QLatin1String("GCM")) || name.contains(QLatin1String("CHACHA20"));
        const bool tls13 = name.startsWith(QLatin1String("TLS_"));
        const bool forwardSecret = name.startsWith(QLatin1String("ECDHE-"));
        if (authenticated && (tls13 || forwardSecret) && cipher.usedBits() >= 128)
            strong.append(cipher);
    }
    return strong;
}

// --- Identité --------------------------------------------------------------------

QSslConfiguration TlsIdentity::serverConfiguration() const
{
    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    configuration.setLocalCertificateChain(chain);
    configuration.setPrivateKey(privateKey);
    configuration.setPeerVerifyMode(QSslSocket::VerifyNone);  // le serveur ne demande pas de certificat au client
    const QList<QSslCipher> ciphers = Tls::strongCiphers();
    if (!ciphers.isEmpty())
        configuration.setCiphers(ciphers);
    return configuration;
}

QVariantMap TlsIdentity::description(const QDateTime &now) const
{
    if (!isValid())
        return {};
    const QSslCertificate certificate = leaf();
    return {
        { QStringLiteral("hostName"), hostName },
        { QStringLiteral("subject"), certificate.subjectInfo(QSslCertificate::CommonName).join(QStringLiteral(", ")) },
        { QStringLiteral("issuer"), certificate.issuerInfo(QSslCertificate::CommonName).join(QStringLiteral(", ")) },
        { QStringLiteral("names"), certificate.subjectAlternativeNames().values(QSsl::DnsEntry).join(QStringLiteral(", ")) },
        { QStringLiteral("validFrom"), certificate.effectiveDate().toLocalTime().toString(QStringLiteral("dd/MM/yyyy")) },
        { QStringLiteral("validTo"), certificate.expiryDate().toLocalTime().toString(QStringLiteral("dd/MM/yyyy")) },
        { QStringLiteral("daysLeft"), int(now.daysTo(certificate.expiryDate())) },
        { QStringLiteral("chainLength"), int(chain.size()) },
    };
}

TlsLoadResult Tls::loadIdentity(const QString &certificatePath, const QString &keyPath, const QString &hostName, const QDateTime &now)
{
    TlsLoadResult result;
    const QString host = hostName.trimmed().toLower();

    if (!isValidHostName(host)) {
        result.error = tr("Nom d'hôte invalide : indiquez le nom DNS du poste tel qu'il figure dans le certificat "
                          "(par exemple regie.mon-eglise.org), pas une adresse IP.");
        return result;
    }

    QString fileError;
    const QByteArray certificateData = readSmallFile(certificatePath, &fileError);
    if (!fileError.isEmpty()) {
        result.error = tr("Certificat : %1").arg(fileError);
        return result;
    }
    const QList<QSslCertificate> chain = QSslCertificate::fromData(certificateData, QSsl::Pem);
    if (chain.isEmpty() || chain.constFirst().isNull()) {
        result.error = tr("Certificat : aucun certificat PEM lisible dans %1.").arg(QFileInfo(certificatePath).fileName());
        return result;
    }
    const QSslCertificate leaf = chain.constFirst();

    if (isSelfIssued(leaf)) {
        result.error = tr("Certificat auto-signé refusé : les téléphones ne le reconnaîtraient pas, et Lyne ne demande "
                          "jamais d'ignorer un avertissement de sécurité. Utilisez un certificat émis par une autorité reconnue.");
        return result;
    }
    if (now < leaf.effectiveDate()) {
        result.error = tr("Certificat pas encore valable (à partir du %1).")
                           .arg(leaf.effectiveDate().toLocalTime().toString(QStringLiteral("dd/MM/yyyy")));
        return result;
    }
    if (now >= leaf.expiryDate()) {
        result.error = tr("Certificat expiré depuis le %1. Renouvelez-le : la liaison chiffrée reste fermée d'ici là, "
                          "sans repli vers une liaison en clair.")
                           .arg(leaf.expiryDate().toLocalTime().toString(QStringLiteral("dd/MM/yyyy")));
        return result;
    }
    if (!certificateCoversHost(leaf, host)) {
        result.error = tr("Le certificat ne couvre pas le nom « %1 ». Noms couverts : %2.")
                           .arg(host, leaf.subjectAlternativeNames().values(QSsl::DnsEntry).join(QStringLiteral(", ")));
        return result;
    }

    const QByteArray keyData = readSmallFile(keyPath, &fileError);
    if (!fileError.isEmpty()) {
        result.error = tr("Clé privée : %1").arg(fileError);
        return result;
    }
    if (keyData.contains("ENCRYPTED")) {
        result.error = tr("Clé privée protégée par mot de passe : ce cas n'est pas pris en charge. Fournissez la clé "
                          "sans mot de passe, dans un fichier lisible par votre seul compte.");
        return result;
    }
    QSslKey key;
    for (const QSsl::KeyAlgorithm algorithm : { QSsl::Rsa, QSsl::Ec }) {
        key = QSslKey(keyData, algorithm, QSsl::Pem, QSsl::PrivateKey);
        if (!key.isNull())
            break;
    }
    if (key.isNull()) {
        result.error = tr("Clé privée : aucune clé RSA ou EC lisible dans %1.").arg(QFileInfo(keyPath).fileName());
        return result;
    }
    if (key.algorithm() != leaf.publicKey().algorithm()) {
        result.error = tr("La clé privée n'est pas du même type que la clé du certificat : ce n'est pas la bonne clé.");
        return result;
    }

    // Points sans urgence.
    const int daysLeft = int(now.daysTo(leaf.expiryDate()));
    if (daysLeft < kExpiryWarningDays)
        result.warnings << QCoreApplication::translate("lyne::Tls", "Le certificat expire dans %n jour(s) : renouvelez-le.", nullptr, daysLeft);
#ifdef Q_OS_UNIX
    const QFile::Permissions permissions = QFile::permissions(keyPath);
    if (permissions & (QFile::ReadGroup | QFile::ReadOther | QFile::WriteGroup | QFile::WriteOther))
        result.warnings << tr("Le fichier de la clé privée est accessible à d'autres comptes de ce poste : restreignez-le (chmod 600).");
#endif

    result.identity.chain = chain;
    result.identity.privateKey = key;
    result.identity.hostName = host;
    return result;
}

QString Tls::selfCheck(const TlsIdentity &identity, quint16 port, const QList<QSslCertificate> &extraTrustAnchors, int timeoutMs)
{
    if (!identity.isValid())
        return tr("identité TLS incomplète");

    QSslConfiguration configuration = QSslConfiguration::defaultConfiguration();
    configuration.setProtocol(QSsl::TlsV1_2OrLater);
    configuration.setPeerVerifyMode(QSslSocket::VerifyPeer);
    QList<QSslCertificate> anchors = QSslConfiguration::systemCaCertificates();
    anchors.append(extraTrustAnchors);
    configuration.setCaCertificates(anchors);

    QSslSocket socket;
    socket.setSslConfiguration(configuration);
    socket.setPeerVerifyName(identity.hostName);

    QString failure;
    QEventLoop loop;
    QObject::connect(&socket, &QSslSocket::encrypted, &loop, &QEventLoop::quit);
    QObject::connect(&socket, &QSslSocket::sslErrors, &loop, [&](const QList<QSslError> &errors) {
        QStringList texts;
        for (const QSslError &error : errors)
            texts << error.errorString();
        failure = texts.join(QStringLiteral(" ; "));
        // Aucune erreur n'est ignorée : la poignée de main échoue.
    });
    QObject::connect(&socket, &QSslSocket::errorOccurred, &loop, [&](QAbstractSocket::SocketError) {
        if (failure.isEmpty())
            failure = socket.errorString();
        loop.quit();
    });
    QTimer::singleShot(timeoutMs, &loop, [&] {
        if (failure.isEmpty())
            failure = tr("pas de réponse du serveur");
        loop.quit();
    });

    socket.connectToHostEncrypted(QStringLiteral("127.0.0.1"), port, identity.hostName);
    loop.exec();

    const bool encrypted = socket.isEncrypted();
    socket.abort();
    if (encrypted)
        return {};
    return failure.isEmpty() ? tr("poignée de main TLS refusée") : failure;
}

} // namespace lyne
