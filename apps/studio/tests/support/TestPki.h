#pragma once

// Autorité de certification de TEST, fabriquée à la volée avec l'outil
// openssl du poste dans un dossier temporaire. Elle sert à essayer la liaison
// chiffrée avec une vraie vérification de chaîne, sans jamais désactiver de
// contrôle : le client d'essai fait confiance à cette autorité explicitement.
// Rien de tout cela n'est livré ni réutilisé : clés et certificats
// disparaissent avec le dossier temporaire.

#include <QDir>
#include <QFile>
#include <QProcess>
#include <QSslCertificate>
#include <QStandardPaths>
#include <QString>
#include <QTemporaryDir>

namespace lynetest {

struct TestPki {
    QTemporaryDir dir;
    QString error;  // vide si tout a été généré

    QString path(const QString &name) const { return dir.filePath(name); }
    bool ok() const { return error.isEmpty(); }

    // Autorité racine de test.
    QList<QSslCertificate> anchors() const { return QSslCertificate::fromPath(path("ca.pem"), QSsl::Pem); }

    static QString tool() { return QStandardPaths::findExecutable(QStringLiteral("openssl")); }

    bool run(const QStringList &arguments)
    {
        if (!error.isEmpty())
            return false;
        QProcess process;
        process.setWorkingDirectory(dir.path());
        process.start(tool(), arguments);
        if (!process.waitForFinished(30000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0) {
            error = QStringLiteral("openssl %1 : %2").arg(arguments.join(QLatin1Char(' ')),
                                                           QString::fromUtf8(process.readAllStandardError()).left(400));
            return false;
        }
        return true;
    }

    // Certificat de serveur signé par l'autorité de test, pour les noms donnés.
    bool issue(const QString &name, const QStringList &dnsNames, int days = 3)
    {
        QStringList entries;
        for (const QString &dns : dnsNames)
            entries << QStringLiteral("DNS:") + dns;
        QFile config(path(name + ".cnf"));
        if (!config.open(QIODevice::WriteOnly))
            return false;
        config.write("[req]\ndistinguished_name = dn\nprompt = no\n[dn]\nCN = " + dnsNames.constFirst().toUtf8() + "\n"
                     "[v3_server]\nbasicConstraints = critical, CA:FALSE\n"
                     "keyUsage = critical, digitalSignature, keyEncipherment\nextendedKeyUsage = serverAuth\n"
                     "subjectAltName = " + entries.join(QStringLiteral(", ")).toUtf8() + "\n");
        config.close();
        return run({ "req", "-newkey", "rsa:2048", "-nodes", "-keyout", name + ".key", "-out", name + ".csr", "-config", name + ".cnf" })
            && run({ "x509", "-req", "-in", name + ".csr", "-CA", "ca.pem", "-CAkey", "ca.key", "-CAcreateserial", "-out",
                     name + ".pem", "-days", QString::number(days), "-sha256", "-extfile", name + ".cnf", "-extensions", "v3_server" })
            && QFile::setPermissions(path(name + ".key"), QFile::ReadOwner | QFile::WriteOwner);
    }

    TestPki()
    {
        if (tool().isEmpty()) {
            error = QStringLiteral("outil openssl absent de ce poste");
            return;
        }
        QFile config(path("ca.cnf"));
        if (!config.open(QIODevice::WriteOnly)) {
            error = QStringLiteral("dossier temporaire inutilisable");
            return;
        }
        config.write("[req]\ndistinguished_name = dn\nprompt = no\n[dn]\nCN = Lyne - autorite de TEST\n"
                     "[v3_ca]\nbasicConstraints = critical, CA:TRUE\nkeyUsage = critical, keyCertSign, cRLSign\n"
                     "subjectKeyIdentifier = hash\n"
                     "[v3_server]\nbasicConstraints = critical, CA:FALSE\n"
                     "keyUsage = critical, digitalSignature, keyEncipherment\nextendedKeyUsage = serverAuth\n"
                     "subjectAltName = DNS:localhost\n");
        config.close();
        run({ "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", "ca.key", "-out", "ca.pem", "-days", "3", "-sha256",
              "-config", "ca.cnf", "-extensions", "v3_ca" });
        // Certificat habituel des essais : le poste s'appelle « localhost ».
        issue("server", { "localhost", "regie.exemple.test", "*.salle.exemple.test" });
    }
};

} // namespace lynetest
