#include "control/BroadcastGateway.h"

#include "core/Journal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QTimer>

#include <csignal>
#include <thread>
#ifdef Q_OS_MACOS
#include <libproc.h>
#endif

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("broadcast");

QByteArray quoted(const QString &text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\")).replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return '"' + escaped.toUtf8() + '"';
}
} // namespace

BroadcastGateway::BroadcastGateway(const QString &workDirectory, QObject *parent)
    : QObject(parent)
    , m_directory(workDirectory)
    , m_binary(defaultBinary())
{
    m_process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&m_process, &QProcess::readyRead, this, [this] {
        m_lastOutput = QString::fromUtf8(m_process.readAll()).trimmed().right(400);
    });
    connect(&m_process, &QProcess::stateChanged, this, &BroadcastGateway::stateChanged);
    // Le numéro du processus, à chaque démarrage (relances comprises) : de quoi le retrouver si Lyne s'arrête brutalement.
    connect(&m_process, &QProcess::started, this, [this] {
        if (QFile pid(pidPath()); pid.open(QIODevice::WriteOnly | QIODevice::Truncate))
            pid.write(QByteArray::number(m_process.processId()));
    });
    connect(&m_process, &QProcess::finished, this, [this](int code) {
        if (m_stopping)
            return;
        // Arrêt inattendu : la raison au journal, et une relance (la configuration est déjà sur le disque).
        m_error = tr("La passerelle vidéo s'est arrêtée (code %1) : %2").arg(code).arg(m_lastOutput);
        logWarning(kCategory, m_error);
        emit stateChanged();
        QTimer::singleShot(2000, this, [this] {
            if (!m_stopping && !isRunning() && !m_written.isEmpty())
                m_process.start(m_binary, { QDir(m_directory).filePath(QStringLiteral("mediamtx.yml")) });
        });
    });
}

BroadcastGateway::~BroadcastGateway()
{
    stop();
}

QString BroadcastGateway::defaultBinary()
{
    // L'application livrée (tools/package-macos.sh) embarque MediaMTX dans ses ressources : il est pris en premier.
    const QString bundled = QCoreApplication::applicationDirPath() + QStringLiteral("/../Resources/mediamtx/mediamtx");
    if (QFileInfo(bundled).isExecutable())
        return QFileInfo(bundled).canonicalFilePath();
    // Poste de développement : installé par tools/fetch-mediamtx.sh.
    const QString deps = qEnvironmentVariableIsSet("LYNE_MEDIA_DEPS") ? qEnvironmentVariable("LYNE_MEDIA_DEPS")
                                                                      : QDir::homePath() + QStringLiteral("/Library/Caches/LyneStudio/media-deps");
    return deps + QStringLiteral("/mediamtx/mediamtx");
}

bool BroadcastGateway::isAvailable() const
{
    return QFileInfo(m_binary).isExecutable();
}

QByteArray BroadcastGateway::configuration(const QList<BroadcastHub::Phone> &phones) const
{
    QByteArray yaml;
    yaml += "# Écrit par Lyne Studio (passerelle de Lyne Broadcast). Ne pas modifier : réécrit à chaque appairage.\n";
    yaml += "logLevel: warn\nlogDestinations: [stdout]\n";
    yaml += "api: false\nmetrics: false\npprof: false\nplayback: false\n";
    // MoQ (Media over QUIC, apparu en v1.22) ouvrait sinon 8892 et 8893 sur toutes les interfaces : coupé aussi.
    yaml += "rtsp: false\nrtmp: false\nhls: false\nmoq: false\n";
    // WHIP en https seulement : les accès du téléphone ne passent jamais en clair.
    yaml += "webrtc: true\nwebrtcEncryption: true\n";
    yaml += "webrtcServerKey: " + quoted(m_privateKey) + "\nwebrtcServerCert: " + quoted(m_certificate) + "\n";
    yaml += "webrtcAddress: :" + QByteArray::number(m_ports.webrtc) + "\n";
    yaml += "webrtcLocalUDPAddress: :" + QByteArray::number(m_ports.iceUdp) + "\n";
    yaml += "webrtcLocalTCPAddress: \"\"\nwebrtcIPsFromInterfaces: true\nwebrtcICEServers2: []\n";
    // Relecture sur ce poste (127.0.0.1) : aucune perte possible, la marge de retransmission SRT n'a pas à être grande.
    yaml += "srt: true\nsrtAddress: 127.0.0.1:" + QByteArray::number(m_ports.srt) + "\nsrtMinLatency: " + QByteArray::number(kReadLatencyMs) + "ms\n";
    yaml += "authMethod: internal\nauthInternalUsers:\n";
    for (const BroadcastHub::Phone &phone : phones) {
        // Chaque téléphone ne publie que sur son chemin.
        yaml += "  - user: " + quoted(phone.publishUser) + "\n    pass: " + quoted(phone.publishPass) + "\n    ips: []\n";
        yaml += "    permissions:\n      - action: publish\n        path: " + quoted(phone.id) + "\n";
    }
    // Lyne relit tous les téléphones, depuis ce poste seulement.
    yaml += "  - user: any\n    pass:\n    ips: [\"127.0.0.1\", \"::1\"]\n    permissions:\n      - action: read\n        path:\n";
    yaml += "paths:\n";
    for (const BroadcastHub::Phone &phone : phones)
        yaml += "  " + quoted(phone.id) + ": {}\n";
    return yaml;
}

QJsonObject BroadcastGateway::ingestFor(const QString &phoneId, const QString &lanAddress) const
{
    return { { QStringLiteral("protocol"), QStringLiteral("whip") },
             { QStringLiteral("whip_url"), QStringLiteral("https://%1:%2/%3/whip").arg(lanAddress).arg(m_ports.webrtc).arg(phoneId) },
             { QStringLiteral("ice_servers"), QJsonArray {} } };
}

QString BroadcastGateway::readUrl(const QString &phoneId) const
{
    return QStringLiteral("srt://127.0.0.1:%1?streamid=read:%2").arg(m_ports.srt).arg(phoneId);
}

bool BroadcastGateway::apply(const QList<BroadcastHub::Phone> &phones)
{
    if (phones.isEmpty()) {
        stop();
        return true;
    }
    if (!isAvailable()) {
        m_error = tr("Passerelle vidéo absente : lancez tools/fetch-mediamtx.sh (MediaMTX).");
        emit stateChanged();
        return false;
    }
    if (m_certificate.isEmpty() || m_privateKey.isEmpty()) {
        m_error = tr("Pas de clé pour chiffrer la passerelle vidéo : elle ne démarre pas en clair.");
        emit stateChanged();
        return false;
    }
    const QByteArray yaml = configuration(phones);
    const QString path = QDir(m_directory).filePath(QStringLiteral("mediamtx.yml"));
    if (yaml != m_written) {
        QDir().mkpath(m_directory);
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            m_error = tr("Impossible d'écrire la configuration de la passerelle : %1").arg(path);
            emit stateChanged();
            return false;
        }
        file.write(yaml);
        file.close();
        // Accès des téléphones : lisible par l'utilisateur seul.
        QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
        m_written = yaml;
    }
    if (isRunning())
        return true;   // MediaMTX relit sa configuration de lui-même
    stopLeftover();
    m_stopping = false;
    m_error.clear();
    m_process.setWorkingDirectory(m_directory);
    m_process.start(m_binary, { path });
    if (!m_process.waitForStarted(5000)) {
        m_error = tr("La passerelle vidéo ne démarre pas : %1").arg(m_process.errorString());
        emit stateChanged();
        return false;
    }
    logInfo(kCategory, tr("Passerelle vidéo démarrée (WHIP :%1, SRT local :%2).").arg(m_ports.webrtc).arg(m_ports.srt));
    emit stateChanged();
    return true;
}

void BroadcastGateway::stop()
{
    m_stopping = true;
    if (m_process.state() != QProcess::NotRunning) {
        m_process.terminate();
        if (!m_process.waitForFinished(3000))
            m_process.kill();
        m_process.waitForFinished(2000);
    }
    QFile::remove(pidPath());
    m_written.clear();
}

QString BroadcastGateway::pidPath() const
{
    return QDir(m_directory).filePath(QStringLiteral("mediamtx.pid"));
}

void BroadcastGateway::stopLeftover()
{
    QFile file(pidPath());
    if (!file.open(QIODevice::ReadOnly))
        return;
    const qint64 pid = file.readAll().trimmed().toLongLong();
    file.close();
    QFile::remove(pidPath());
    if (pid <= 1 || ::kill(pid_t(pid), 0) != 0)
        return;   // déjà arrêtée
#ifdef Q_OS_MACOS
    // Seulement notre MediaMTX : un numéro de processus réutilisé par un autre programme n'est jamais touché.
    char path[PROC_PIDPATHINFO_MAXSIZE] = {};
    if (proc_pidpath(int(pid), path, sizeof(path)) <= 0 || QFileInfo(QString::fromUtf8(path)).canonicalFilePath() != QFileInfo(m_binary).canonicalFilePath())
        return;
#else
    return;
#endif
    logWarning(kCategory, tr("Une passerelle vidéo restée d'une session précédente (processus %1) est arrêtée.").arg(pid));
    ::kill(pid_t(pid), SIGTERM);
    for (int i = 0; i < 30 && ::kill(pid_t(pid), 0) == 0; ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (::kill(pid_t(pid), 0) == 0)
        ::kill(pid_t(pid), SIGKILL);
}

} // namespace lyne
