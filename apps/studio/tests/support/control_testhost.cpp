// Hôte d'essai du serveur de contrôle : les vraies classes de Lyne Studio
// (session de direct, serveur de contrôle, serveur HTTP de Lyne Remote) avec
// un service d'exemple, pilotables depuis un script. Il sert aux essais de
// bout en bout de la télécommande (apps/remote/e2e) et n'est pas livré.
//
// Écoute sur la boucle locale uniquement.
// Sortie standard : un objet JSON par ligne (événements).
// Entrée standard : une commande par ligne —
//     approve <rôle> | refuse | revoke | black on|off | next | stop | start <port> | quit
// L'hôte s'arrête quand son entrée standard se ferme : pas de processus orphelin.

#include "content/SlideBuilder.h"
#include "control/LocalControlServer.h"
#include "control/RemoteHttpServer.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTemporaryDir>

#include <cstdio>

using namespace lyne;

namespace {

void emitEvent(const QString &event, QJsonObject fields = {})
{
    fields.insert(QStringLiteral("event"), event);
    std::fputs(QJsonDocument(fields).toJson(QJsonDocument::Compact).constData(), stdout);
    std::fputc('\n', stdout);
    std::fflush(stdout);
}

QString firstPending(const LocalControlServer &control)
{
    const QVariantList pending = control.pendingRequests();
    return pending.isEmpty() ? QString() : pending.constFirst().toMap().value(QStringLiteral("sessionId")).toString();
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);

    QCommandLineParser parser;
    parser.addHelpOption();
    const QCommandLineOption remoteDir(QStringLiteral("remote-dir"), QStringLiteral("Dossier de la PWA compilée à servir."),
                                       QStringLiteral("dossier"));
    const QCommandLineOption portOption(QStringLiteral("port"), QStringLiteral("Port du serveur de contrôle (0 : libre)."),
                                        QStringLiteral("port"), QStringLiteral("0"));
    parser.addOptions({ remoteDir, portOption });
    parser.process(app);

    QTemporaryDir data;
    Library library;
    if (!library.open(data.path())) {
        emitEvent(QStringLiteral("fatal"), { { QStringLiteral("error"), library.lastError() } });
        return 1;
    }
    ServiceDocument document(&library);
    LiveSession live(&document, &library);
    document.create(QStringLiteral("Service d'essai"));
    document.addItem(SlideBuilder::sectionItem(QStringLiteral("Louange")));
    ServiceItem song = SlideBuilder::freeItem(QStringLiteral("Chant d'ouverture"));
    song.slides = { SlideBuilder::textSlide(QStringLiteral("Premier couplet"), QStringLiteral("Couplet 1")),
                    SlideBuilder::textSlide(QStringLiteral("Le refrain"), QStringLiteral("Refrain")),
                    SlideBuilder::textSlide(QStringLiteral("Second couplet"), QStringLiteral("Couplet 2")) };
    document.addItem(song);
    document.addItem(SlideBuilder::announcementItem(QStringLiteral("Annonces"), QStringLiteral("Repas fraternel dimanche")));
    live.start();

    RemoteHttpServer http;
    if (parser.isSet(remoteDir))
        http.setRootDirectory(parser.value(remoteDir));
    LocalControlServer control(&live);
    control.setHttpServer(&http);

    QObject::connect(&control, &LocalControlServer::pairingChanged, &app, [&control] {
        if (!control.pairingCode().isEmpty())
            emitEvent(QStringLiteral("pairing"), { { QStringLiteral("code"), control.pairingCode() },
                                                   { QStringLiteral("pairingUrl"), control.pairingUrl() } });
    });
    QObject::connect(&control, &LocalControlServer::approvalRequested, &app,
                     [](const QString &sessionId, const QString &name) {
                         emitEvent(QStringLiteral("request"), { { QStringLiteral("sessionId"), sessionId },
                                                                { QStringLiteral("name"), name } });
                     });
    QObject::connect(&control, &LocalControlServer::sessionsChanged, &app, [&control] {
        emitEvent(QStringLiteral("sessions"), { { QStringLiteral("count"), control.sessionCount() },
                                                { QStringLiteral("pending"), int(control.pendingRequests().size()) } });
    });
    QObject::connect(&live, &LiveSession::changed, &app, [&live] {
        static QJsonObject last;
        const QJsonObject snapshot = live.snapshot();
        const QJsonObject summary { { QStringLiteral("itemIndex"), snapshot.value(QStringLiteral("itemIndex")) },
                                    { QStringLiteral("slideIndex"), snapshot.value(QStringLiteral("slideIndex")) },
                                    { QStringLiteral("black"), snapshot.value(QStringLiteral("black")) },
                                    { QStringLiteral("safety"), snapshot.value(QStringLiteral("safety")) } };
        if (summary != last) {
            last = summary;
            emitEvent(QStringLiteral("state"), summary);
        }
    });

    if (!control.start(parser.value(portOption).toInt(), false)) {
        emitEvent(QStringLiteral("fatal"), { { QStringLiteral("error"), control.errorText() } });
        return 1;
    }
    emitEvent(QStringLiteral("listening"), { { QStringLiteral("wsPort"), control.port() },
                                             { QStringLiteral("address"), control.address() },
                                             { QStringLiteral("httpPort"), http.port() },
                                             { QStringLiteral("remoteUrl"), control.remoteUrl() },
                                             { QStringLiteral("code"), control.pairingCode() },
                                             { QStringLiteral("pairingUrl"), control.pairingUrl() } });

#ifdef Q_OS_UNIX
    QFile input;
    if (!input.open(stdin, QIODevice::ReadOnly | QIODevice::Unbuffered)) {
        emitEvent(QStringLiteral("fatal"), { { QStringLiteral("error"), QStringLiteral("entrée standard illisible") } });
        return 1;
    }
    QSocketNotifier notifier(fileno(stdin), QSocketNotifier::Read);
    QObject::connect(&notifier, &QSocketNotifier::activated, &app, [&] {
        const QByteArray raw = input.readLine();
        if (raw.isEmpty()) {  // entrée fermée : le script qui nous pilotait est parti
            notifier.setEnabled(false);
            app.quit();
            return;
        }
        const QStringList words = QString::fromUtf8(raw).simplified().split(QLatin1Char(' '), Qt::SkipEmptyParts);
        if (words.isEmpty())
            return;
        const QString verb = words.at(0);
        const QString argument = words.value(1);
        bool ok = true;
        if (verb == QLatin1String("approve"))
            ok = control.approve(firstPending(control), argument);
        else if (verb == QLatin1String("refuse"))
            control.refuse(firstPending(control));
        else if (verb == QLatin1String("revoke"))
            control.revokeAll();
        else if (verb == QLatin1String("black"))
            live.setBlack(argument == QLatin1String("on"));
        else if (verb == QLatin1String("next"))
            ok = live.next();
        else if (verb == QLatin1String("stop"))
            control.stop();
        else if (verb == QLatin1String("start"))  // comme une régie relancée : les anciens jetons ne valent plus rien
            ok = control.start(argument.toInt(), false);
        else if (verb == QLatin1String("quit"))
            app.quit();
        else
            ok = false;
        emitEvent(QStringLiteral("done"), { { QStringLiteral("command"), verb }, { QStringLiteral("ok"), ok } });
    });
#endif

    return app.exec();
}
