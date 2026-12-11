#include "content/PdfPages.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QUrl>

namespace lyne::OfficeRenderer {

QString soffice()
{
    const QString forced = QProcessEnvironment::systemEnvironment().value(QStringLiteral("LYNE_SOFFICE"));
    if (!forced.isEmpty())
        return QFileInfo(forced).isExecutable() ? forced : QString();
    const QString found = QStandardPaths::findExecutable(QStringLiteral("soffice"));
    if (!found.isEmpty())
        return found;
    for (const QString &candidate : { QStringLiteral("/Applications/LibreOffice.app/Contents/MacOS/soffice"),
                                      QStringLiteral("C:/Program Files/LibreOffice/program/soffice.exe"),
                                      QStringLiteral("/usr/bin/soffice") }) {
        if (QFileInfo(candidate).isExecutable())
            return candidate;
    }
    return {};
}

QString toPdf(const QString &file, const QString &outputDir, int timeoutMs, QString *error)
{
    const QString program = soffice();
    if (program.isEmpty()) {
        if (error)
            *error = QStringLiteral("LibreOffice n'est pas installé sur ce poste.");
        return {};
    }
    // Un profil à part, jeté ensuite : rien ne touche aux réglages LibreOffice de l'utilisateur, et une
    // fenêtre LibreOffice déjà ouverte ne bloque pas la conversion.
    QTemporaryDir profile;
    QProcess process;
    process.setProgram(program);
    process.setArguments({ QStringLiteral("-env:UserInstallation=") + QUrl::fromLocalFile(profile.path()).toString(),
                           QStringLiteral("--headless"), QStringLiteral("--norestore"), QStringLiteral("--nologo"),
                           QStringLiteral("--convert-to"), QStringLiteral("pdf"), QStringLiteral("--outdir"), outputDir, file });
    process.setProcessChannelMode(QProcess::MergedChannels);
    process.start();
    if (!process.waitForStarted(10000)) {
        if (error)
            *error = QStringLiteral("LibreOffice n'a pas démarré : %1").arg(process.errorString());
        return {};
    }
    if (!process.waitForFinished(timeoutMs)) {
        process.kill();
        process.waitForFinished(3000);
        if (error)
            *error = QStringLiteral("LibreOffice n'a pas fini en %1 s : conversion abandonnée.").arg(timeoutMs / 1000);
        return {};
    }
    const QString pdf = QDir(outputDir).filePath(QFileInfo(file).completeBaseName() + QStringLiteral(".pdf"));
    if (process.exitCode() != 0 || !QFileInfo::exists(pdf)) {
        if (error)
            *error = QStringLiteral("LibreOffice n'a pas produit de PDF (code %1) : %2")
                         .arg(process.exitCode()).arg(QString::fromLocal8Bit(process.readAll()).trimmed().left(300));
        return {};
    }
    return pdf;
}

} // namespace lyne::OfficeRenderer
