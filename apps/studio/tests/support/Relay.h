#pragma once

// Relais TCP entre un poste d'essai et la vraie API : il transmet chaque
// requête telle quelle, et peut simuler les pannes qu'on ne sait pas
// provoquer autrement — serveur injoignable, ou réponse perdue alors que le
// serveur a bien traité la requête.

#include <QPointer>
#include <QTcpServer>
#include <QTcpSocket>

namespace lyne::testing {

class Relay : public QObject
{
public:
    int target = 0;                 // port de la vraie API
    bool refuse = false;            // coupe sans rien transmettre : serveur injoignable
    bool dropNextAnswer = false;    // transmet la requête, mais jette la réponse
    bool dropNextWriteAnswer = false;   // idem, pour la prochaine requête POST seulement
    int forwarded = 0;
    int dropped = 0;

    bool listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    int port() const { return m_server.serverPort(); }
    QString url() const { return QStringLiteral("http://127.0.0.1:%1").arg(port()); }

    Relay()
    {
        connect(&m_server, &QTcpServer::newConnection, this, [this] {
            while (QTcpSocket *client = m_server.nextPendingConnection())
                serve(client);
        });
    }

private:
    void serve(QTcpSocket *client)
    {
        auto *request = new QByteArray;
        connect(client, &QTcpSocket::disconnected, client, [client, request] {
            delete request;
            client->deleteLater();
        });
        connect(client, &QTcpSocket::readyRead, this, [this, client, request] {
            request->append(client->readAll());
            const qsizetype end = request->indexOf("\r\n\r\n");
            if (end < 0)
                return;
            qsizetype length = 0;
            for (const QByteArray &line : request->left(end).split('\n')) {
                if (line.toLower().startsWith("content-length:"))
                    length = line.mid(15).trimmed().toLongLong();
            }
            if (request->size() < end + 4 + length)
                return;
            if (refuse) {
                client->abort();
                return;
            }

            // Une requête par connexion vers l'API : sa fermeture marque la fin de la réponse.
            QByteArray head = request->left(end);
            QList<QByteArray> lines = head.split('\n');
            for (qsizetype i = lines.size() - 1; i > 0; --i) {
                if (lines.at(i).toLower().startsWith("connection:"))
                    lines.removeAt(i);
            }
            QByteArray forwardedRequest;
            for (const QByteArray &line : std::as_const(lines))
                forwardedRequest += line.trimmed() + "\r\n";
            forwardedRequest += "Connection: close\r\n\r\n" + request->mid(end + 4, length);
            const bool isWrite = request->startsWith("POST ");
            request->clear();

            const bool drop = dropNextAnswer || (dropNextWriteAnswer && isWrite);
            if (drop) {
                dropNextAnswer = false;
                if (isWrite)
                    dropNextWriteAnswer = false;
            }
            auto *upstream = new QTcpSocket(this);
            auto *answer = new QByteArray;
            connect(upstream, &QTcpSocket::connected, upstream, [upstream, forwardedRequest] { upstream->write(forwardedRequest); });
            connect(upstream, &QTcpSocket::readyRead, upstream, [upstream, answer] { answer->append(upstream->readAll()); });
            connect(upstream, &QTcpSocket::disconnected, this, [this, upstream, answer, client = QPointer<QTcpSocket>(client), drop] {
                ++forwarded;
                if (client) {
                    if (drop) {
                        ++dropped;
                        client->abort();   // le serveur a répondu, le poste n'en saura rien
                    } else {
                        client->write(*answer);
                        client->disconnectFromHost();
                    }
                }
                delete answer;
                upstream->deleteLater();
            });
            connect(upstream, &QTcpSocket::errorOccurred, this, [upstream, client = QPointer<QTcpSocket>(client)](QAbstractSocket::SocketError error) {
                if (error != QAbstractSocket::RemoteHostClosedError && client)
                    client->abort();
                Q_UNUSED(upstream);
            });
            upstream->connectToHost(QHostAddress::LocalHost, quint16(target));
        });
    }

    QTcpServer m_server;
};

} // namespace lyne::testing
