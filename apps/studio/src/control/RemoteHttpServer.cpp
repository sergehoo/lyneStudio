#include "control/RemoteHttpServer.h"

#include "control/TlsIdentity.h"
#include "core/Journal.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QUrl>

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("télécommande");

QByteArray statusText(int status)
{
    switch (status) {
    case 200:
        return "OK";
    case 400:
        return "Bad Request";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 413:
        return "Content Too Large";
    case 421:
        return "Misdirected Request";
    case 431:
        return "Request Header Fields Too Large";
    case 503:
        return "Service Unavailable";
    default:
        return "Error";
    }
}
} // namespace

RemoteHttpServer::RemoteHttpServer(QObject *parent)
    : QObject(parent)
{
}

RemoteHttpServer::~RemoteHttpServer()
{
    stop();
}

void RemoteHttpServer::setRootDirectory(const QString &directory)
{
    m_root = directory.isEmpty() ? QString() : QDir(directory).canonicalPath();
}

bool RemoteHttpServer::hasContent() const
{
    return !m_root.isEmpty() && QFileInfo(QDir(m_root).filePath(QStringLiteral("index.html"))).isFile();
}

QString RemoteHttpServer::bundledDirectory()
{
    QStringList candidates;
    const QString appDir = QCoreApplication::applicationDirPath();
    candidates << appDir + QStringLiteral("/../Resources/remote")  // paquet macOS
               << appDir + QStringLiteral("/remote");              // à côté de l'exécutable
    for (const QString &candidate : std::as_const(candidates)) {
        if (QFileInfo(QDir(candidate).filePath(QStringLiteral("index.html"))).isFile())
            return QDir(candidate).canonicalPath();
    }
    return {};
}

QByteArray RemoteHttpServer::contentType(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("html"))
        return "text/html; charset=utf-8";
    if (suffix == QLatin1String("js") || suffix == QLatin1String("mjs"))
        return "text/javascript; charset=utf-8";
    if (suffix == QLatin1String("css"))
        return "text/css; charset=utf-8";
    if (suffix == QLatin1String("json") || suffix == QLatin1String("map"))
        return "application/json; charset=utf-8";
    if (suffix == QLatin1String("webmanifest"))
        return "application/manifest+json; charset=utf-8";
    if (suffix == QLatin1String("svg"))
        return "image/svg+xml";
    if (suffix == QLatin1String("png"))
        return "image/png";
    if (suffix == QLatin1String("ico"))
        return "image/x-icon";
    if (suffix == QLatin1String("woff2"))
        return "font/woff2";
    if (suffix == QLatin1String("txt"))
        return "text/plain; charset=utf-8";
    return "application/octet-stream";
}

bool RemoteHttpServer::isListening() const
{
    return m_server && m_server->isListening();
}

int RemoteHttpServer::port() const
{
    return isListening() ? m_server->serverPort() : 0;
}

void RemoteHttpServer::setAllowedHosts(const QStringList &hosts)
{
    m_allowedHosts.clear();
    for (const QString &host : hosts)
        m_allowedHosts << host.toLower();
}

bool RemoteHttpServer::start(int port, const TlsIdentity *identity)
{
    stop();
    m_errorText.clear();
    m_secure = false;

    if (!hasContent()) {
        m_errorText = tr("Les fichiers de Lyne Remote sont absents de cette installation.");
        emit listeningChanged();
        return false;
    }

    QHostAddress bindAddress(QHostAddress::LocalHost);
    if (identity) {
        if (!identity->isValid()) {
            m_errorText = tr("Identité TLS invalide : la page n'est pas servie sur le réseau local.");
            emit listeningChanged();
            return false;
        }
        auto *secureServer = new QSslServer(this);
        secureServer->setSslConfiguration(identity->serverConfiguration());
        m_server = secureServer;
        m_secure = true;
        bindAddress = QHostAddress(QHostAddress::AnyIPv4);
    } else {
        m_server = new QTcpServer(this);
    }
    connect(m_server, &QTcpServer::pendingConnectionAvailable, this, &RemoteHttpServer::onNewConnection);

    if (!m_server->listen(bindAddress, quint16(port))) {
        m_errorText = tr("Impossible de servir Lyne Remote sur le port %1 : %2").arg(port).arg(m_server->errorString());
        logError(kCategory, m_errorText);
        m_server->deleteLater();
        m_server = nullptr;
        m_secure = false;
        emit listeningChanged();
        return false;
    }

    logInfo(kCategory, tr("Lyne Remote servie sur le port %1 (%2).")
                           .arg(m_server->serverPort())
                           .arg(m_secure ? tr("HTTPS, réseau local") : tr("ce poste uniquement")));
    emit listeningChanged();
    return true;
}

void RemoteHttpServer::stop()
{
    if (!m_server)
        return;
    const auto sockets = m_server->findChildren<QTcpSocket *>();
    for (QTcpSocket *socket : sockets) {
        socket->disconnect(this);
        socket->abort();
        socket->deleteLater();
    }
    m_connections = 0;
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    m_secure = false;
    emit listeningChanged();
}

void RemoteHttpServer::onNewConnection()
{
    while (QTcpSocket *socket = m_server->nextPendingConnection()) {
        connect(socket, &QTcpSocket::disconnected, this, [this, socket] {
            --m_connections;
            socket->deleteLater();
        });
        ++m_connections;
        if (m_connections > kMaxConnections) {
            respondError(socket, 503);
            continue;
        }
        connect(socket, &QTcpSocket::readyRead, this, [this, socket] { onReadyRead(socket); });
        // Une connexion qui ne demande rien n'occupe pas le poste indéfiniment.
        QTimer::singleShot(kIdleTimeoutMs, socket, [socket] { socket->abort(); });
    }
}

// Chemin du fichier demandé, ou chaîne vide s'il n'existe pas ou sort du dossier servi.
QString RemoteHttpServer::resolve(const QString &urlPath) const
{
    if (m_root.isEmpty() || !urlPath.startsWith(QLatin1Char('/')) || urlPath.contains(QLatin1Char('\\'))
        || urlPath.contains(QChar(0)))
        return {};

    QString relative = urlPath.mid(1);
    if (relative.isEmpty())
        relative = QStringLiteral("index.html");
    const QStringList parts = relative.split(QLatin1Char('/'));
    for (const QString &part : parts) {
        // Ni remontée, ni fichier caché, ni segment vide.
        if (part.isEmpty() || part.startsWith(QLatin1Char('.')))
            return {};
    }

    const QFileInfo info(QDir(m_root).filePath(relative));
    if (!info.isFile())
        return {};
    // Un lien symbolique ne doit pas faire sortir du dossier servi.
    const QString canonical = info.canonicalFilePath();
    if (!canonical.startsWith(m_root + QLatin1Char('/')))
        return {};
    return canonical;
}

void RemoteHttpServer::onReadyRead(QTcpSocket *socket)
{
    if (socket->property("lyneAnswered").toBool()) {
        socket->readAll();  // une seule requête par connexion
        return;
    }

    QByteArray buffer = socket->property("lyneBuffer").toByteArray() + socket->readAll();
    const qsizetype end = buffer.indexOf("\r\n\r\n");
    if (end < 0) {
        if (buffer.size() > kMaxHeaderBytes) {
            respondError(socket, 431);
            return;
        }
        socket->setProperty("lyneBuffer", buffer);
        return;
    }
    if (end > kMaxHeaderBytes) {
        respondError(socket, 431);
        return;
    }

    const QList<QByteArray> requestLine = buffer.left(buffer.indexOf("\r\n")).split(' ');
    if (requestLine.size() != 3 || !requestLine.at(2).startsWith("HTTP/1.")) {
        respondError(socket, 400);
        return;
    }
    const QByteArray method = requestLine.at(0);
    const bool headOnly = method == "HEAD";
    if (method != "GET" && !headOnly) {
        respondError(socket, 405);
        return;
    }

    // L'en-tête Host doit désigner ce poste sous un nom attendu : une page
    // d'un autre site qui ferait pointer son nom vers ce poste n'obtient rien.
    if (!m_allowedHosts.isEmpty()) {
        QString host;
        const QList<QByteArray> lines = buffer.left(end).split('\n');
        for (qsizetype i = 1; i < lines.size(); ++i) {
            const QByteArray line = lines.at(i).trimmed();
            if (line.size() > 5 && line.left(5).toLower() == "host:") {
                host = QString::fromLatin1(line.mid(5).trimmed()).toLower();
                break;
            }
        }
        if (!m_allowedHosts.contains(host)) {
            respondError(socket, 421, headOnly);
            return;
        }
    }

    // La requête ne porte que le chemin : ce qui suit « ? » est ignoré.
    QByteArray rawPath = requestLine.at(1);
    const qsizetype query = rawPath.indexOf('?');
    if (query >= 0)
        rawPath.truncate(query);
    const QString path = QUrl::fromPercentEncoding(rawPath);

    if (path == QLatin1String("/config.json")) {
        respond(socket, 200, "application/json; charset=utf-8", QJsonDocument(m_config).toJson(QJsonDocument::Compact), headOnly);
        return;
    }

    const QString filePath = resolve(path);
    if (filePath.isEmpty()) {
        respondError(socket, 404, headOnly);
        return;
    }
    QFile file(filePath);
    if (file.size() > kMaxFileBytes) {
        respondError(socket, 413, headOnly);
        return;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        respondError(socket, 404, headOnly);
        return;
    }
    respond(socket, 200, contentType(filePath), file.readAll(), headOnly);
}

void RemoteHttpServer::respond(QTcpSocket *socket, int status, const QByteArray &type, const QByteArray &body, bool headOnly,
                               const QByteArray &extraHeaders)
{
    socket->setProperty("lyneAnswered", true);

    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + ' ' + statusText(status) + "\r\n";
    head += "Content-Type: " + type + "\r\n";
    head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    // Le poste peut être mis à jour entre deux cultes : jamais de copie périmée.
    head += "Cache-Control: no-cache\r\n";
    head += "X-Content-Type-Options: nosniff\r\n";
    head += "Referrer-Policy: no-referrer\r\n";
    // La page ne charge que ses propres fichiers et ne parle qu'au serveur de contrôle de ce poste.
    head += "Content-Security-Policy: default-src 'self'; connect-src 'self'"
        + (m_controlOrigin.isEmpty() ? QByteArray() : QByteArray(" ") + m_controlOrigin.toLatin1())
        + "; img-src 'self' data:; style-src 'self' 'unsafe-inline'; base-uri 'none'; form-action 'none'; "
          "frame-ancestors 'none'\r\n";
    if (m_secure)
        head += "Strict-Transport-Security: max-age=86400\r\n";
    head += extraHeaders;
    head += "Connection: close\r\n\r\n";

    socket->write(head);
    if (!headOnly)
        socket->write(body);
    socket->disconnectFromHost();  // ferme après l'envoi complet
}

void RemoteHttpServer::respondError(QTcpSocket *socket, int status, bool headOnly)
{
    const QByteArray body = QByteArray::number(status) + ' ' + statusText(status) + '\n';
    respond(socket, status, "text/plain; charset=utf-8", body, headOnly,
            status == 405 ? QByteArray("Allow: GET, HEAD\r\n") : QByteArray());
}

} // namespace lyne
