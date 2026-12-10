#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

class QTcpServer;
class QTcpSocket;

namespace lyne {

struct TlsIdentity;

// Petit serveur HTTP qui remet aux téléphones et tablettes les fichiers de
// la télécommande Lyne Remote (PWA compilée), sans Internet ni cloud.
//
// Périmètre volontairement étroit : fichiers statiques d'un seul dossier,
// requêtes GET et HEAD, plus « /config.json » qui indique à la page où se
// trouve le serveur de contrôle. Il ne reçoit aucune commande : tout passe
// par le serveur de contrôle (WebSocket), jumelage compris.
//
// Sur le réseau local, il ne sert qu'en HTTPS, avec l'identité TLS du poste :
// il n'existe pas de mode réseau en clair. L'en-tête Host doit désigner un
// nom attendu.
class RemoteHttpServer : public QObject
{
    Q_OBJECT

public:
    static constexpr int kMaxHeaderBytes = 8 * 1024;
    static constexpr qint64 kMaxFileBytes = 16 * 1024 * 1024;
    static constexpr int kMaxConnections = 32;
    static constexpr int kIdleTimeoutMs = 10000;

    explicit RemoteHttpServer(QObject *parent = nullptr);
    ~RemoteHttpServer() override;

    // Dossier de la PWA compilée (celui qui contient index.html).
    void setRootDirectory(const QString &directory);
    QString rootDirectory() const { return m_root; }
    bool hasContent() const;

    // Objet renvoyé par « /config.json ».
    void setConfig(const QJsonObject &config) { m_config = config; }

    // Noms « hôte:port » acceptés dans l'en-tête Host (liste vide : pas de contrôle).
    void setAllowedHosts(const QStringList &hosts);
    // Origine du serveur de contrôle (« wss://hôte:port »), seule cible que la
    // page a le droit de joindre en dehors de ses propres fichiers.
    void setControlOrigin(const QString &origin) { m_controlOrigin = origin; }

    // port == 0 : port libre choisi par le système. Sans identité TLS, le
    // serveur n'écoute que sur ce poste ; avec, il sert en HTTPS sur le réseau local.
    bool start(int port, const TlsIdentity *identity = nullptr);
    bool isSecure() const { return m_secure; }
    void stop();
    bool isListening() const;
    int port() const;
    QString errorText() const { return m_errorText; }

    // Dossier de la PWA livré avec l'application, ou chaîne vide s'il n'y en a pas.
    static QString bundledDirectory();
    static QByteArray contentType(const QString &fileName);

signals:
    void listeningChanged();

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void respond(QTcpSocket *socket, int status, const QByteArray &type, const QByteArray &body, bool headOnly,
                 const QByteArray &extraHeaders = {});
    void respondError(QTcpSocket *socket, int status, bool headOnly = false);
    QString resolve(const QString &urlPath) const;

    QTcpServer *m_server = nullptr;
    QString m_root;
    QJsonObject m_config;
    QString m_errorText;
    QStringList m_allowedHosts;
    QString m_controlOrigin;
    int m_connections = 0;
    bool m_secure = false;
};

} // namespace lyne
