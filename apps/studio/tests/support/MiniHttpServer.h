#pragma once

// Très petit serveur HTTP local pour les essais du client de l'API : il
// garde chaque requête reçue telle quelle et répond ce que l'essai décide.

#include <QHash>
#include <QTcpServer>
#include <QTcpSocket>

#include <functional>

namespace lyne::testing {

struct HttpRequest {
    QByteArray method;
    QByteArray target;   // chemin et chaîne de requête, tels que reçus
    QHash<QByteArray, QByteArray> headers;   // noms en minuscules
    QByteArray body;

    QByteArray header(const QByteArray &name) const { return headers.value(name.toLower()); }
};

struct HttpAnswer {
    int status = 200;
    QByteArray body = "{}";
    QList<QByteArray> headers;   // lignes complètes, par exemple « Set-Cookie: a=b »
    bool silent = false;         // ne répond jamais (pour essayer le délai d'attente)
    qint64 declaredLength = -1;  // longueur annoncée, si elle doit différer du corps envoyé (réponse coupée en route)
    QByteArray contentType = "application/json";
};

class MiniHttpServer : public QObject
{
public:
    std::function<HttpAnswer(const HttpRequest &)> handler;
    QList<HttpRequest> requests;

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    int port() const { return m_server.serverPort(); }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(port()); }

    MiniHttpServer()
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *socket = m_server.nextPendingConnection()) {
                auto *buffer = new QByteArray;
                connect(socket, &QTcpSocket::disconnected, socket, [socket, buffer] {
                    delete buffer;
                    socket->deleteLater();
                });
                connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer] {
                    buffer->append(socket->readAll());
                    const qsizetype end = buffer->indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    HttpRequest request;
                    const QList<QByteArray> lines = buffer->left(end).split('\n');
                    const QList<QByteArray> first = lines.constFirst().trimmed().split(' ');
                    request.method = first.value(0);
                    request.target = first.value(1);
                    for (qsizetype i = 1; i < lines.size(); ++i) {
                        const qsizetype colon = lines.at(i).indexOf(':');
                        if (colon > 0)
                            request.headers.insert(lines.at(i).left(colon).trimmed().toLower(), lines.at(i).mid(colon + 1).trimmed());
                    }
                    const qsizetype length = request.header("content-length").toLongLong();
                    if (buffer->size() < end + 4 + length)
                        return;
                    request.body = buffer->mid(end + 4, length);
                    buffer->clear();
                    requests.append(request);

                    const HttpAnswer answer = handler ? handler(request) : HttpAnswer();
                    if (answer.silent)
                        return;
                    QByteArray response = "HTTP/1.1 " + QByteArray::number(answer.status) + " Essai\r\n";
                    response += "Content-Type: " + answer.contentType + "\r\n";
                    response += "Content-Length: " + QByteArray::number(answer.declaredLength >= 0 ? answer.declaredLength : answer.body.size()) + "\r\n";
                    response += "Connection: close\r\n";
                    for (const QByteArray &line : answer.headers)
                        response += line + "\r\n";
                    response += "\r\n" + answer.body;
                    socket->write(response);
                    socket->disconnectFromHost();
                });
            }
        });
    }

private:
    QTcpServer m_server;
};

} // namespace lyne::testing
