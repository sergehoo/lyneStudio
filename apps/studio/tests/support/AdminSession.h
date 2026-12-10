#pragma once

// Session d'un membre de Lyne Admin, pour les gestes d'administration des
// essais de bout en bout (créer une organisation, révoquer un poste, relire
// un service). Appels bloquants : c'est un outil d'essai.

#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QTimer>
#include <QUrl>

namespace lyne::testing {

class AdminSession
{
public:
    struct Answer {
        int status = 0;
        QJsonDocument body;
        QJsonObject object() const { return body.object(); }
    };

    explicit AdminSession(const QString &base)
        : m_base(base)
    {
    }

    bool login(const QString &email, const QString &password)
    {
        if (call("GET", "/api/v1/auth/csrf").status != 200)
            return false;
        return call("POST", "/api/v1/auth/login", QJsonObject { { "email", email }, { "password", password } }).status == 200;
    }

    Answer get(const QString &path) { return call("GET", path); }
    Answer post(const QString &path, const QJsonObject &body = {}) { return call("POST", path, body); }
    Answer remove(const QString &path) { return call("DELETE", path); }

private:
    Answer call(const QByteArray &method, const QString &path, const QJsonObject &body = {})
    {
        QNetworkRequest request(QUrl(m_base + path));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(10000);
        QByteArray payload;
        if (method != "GET") {
            QByteArray token;
            for (const QNetworkCookie &cookie : m_network.cookieJar()->cookiesForUrl(QUrl(m_base + "/api/v1/"))) {
                if (cookie.name() == "csrftoken")
                    token = cookie.value();
            }
            request.setRawHeader("X-CSRFToken", token);
            request.setRawHeader("Origin", m_base.toLatin1());
            request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            payload = QJsonDocument(body).toJson(QJsonDocument::Compact);
        }
        QNetworkReply *reply = m_network.sendCustomRequest(request, method, payload);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(12000, &loop, &QEventLoop::quit);
        loop.exec();
        Answer answer;
        answer.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        answer.body = QJsonDocument::fromJson(reply->readAll());
        reply->deleteLater();
        return answer;
    }

    QString m_base;
    QNetworkAccessManager m_network;
};

} // namespace lyne::testing
