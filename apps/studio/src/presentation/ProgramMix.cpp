#include "presentation/ProgramMix.h"

#include <QCoreApplication>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::ProgramMix", text);
}

const QString kBackground = QStringLiteral("background");
const QString kContent = QStringLiteral("content");
const QString kAnnouncements = QStringLiteral("announcements");
const QString kSafety = QStringLiteral("safety");
const QString kBlack = QStringLiteral("black");
const QStringList kKnown { kBackground, kContent, QStringLiteral("overlay"), kSafety, kBlack };

} // namespace

bool ProgramMix::operator==(const ProgramMix &other) const
{
    return toJson() == other.toJson();
}

QJsonObject ProgramMix::toJson() const
{
    QJsonObject json = unknown;
    QJsonObject backgroundJson { { QStringLiteral("mode"), background.mode }, { QStringLiteral("cleared"), background.cleared } };
    if (!background.mediaId.isEmpty())
        backgroundJson.insert(QStringLiteral("mediaId"), background.mediaId);
    json.insert(kBackground, backgroundJson);
    json.insert(kContent, QJsonObject { { QStringLiteral("cleared"), content.cleared } });
    json.insert(QStringLiteral("overlay"), QJsonObject { { kAnnouncements, overlay.announcements } });
    json.insert(kSafety, safety);
    json.insert(kBlack, black);
    return json;
}

ProgramMix ProgramMix::fromJson(const QJsonObject &json)
{
    ProgramMix mix;
    const QJsonObject background = json.value(kBackground).toObject();
    const QString mode = background.value(QStringLiteral("mode")).toString();
    mix.background.mediaId = background.value(QStringLiteral("mediaId")).toString();
    mix.background.mode = mode == QLatin1String("pinned") && !mix.background.mediaId.isEmpty() ? mode : QStringLiteral("slide");
    if (!mix.background.isPinned())
        mix.background.mediaId.clear();
    mix.background.cleared = background.value(QStringLiteral("cleared")).toBool(false);
    mix.content.cleared = json.value(kContent).toObject().value(QStringLiteral("cleared")).toBool(false);
    mix.overlay.announcements = json.value(QStringLiteral("overlay")).toObject().value(kAnnouncements).toBool(false);
    mix.safety = json.value(kSafety).toBool(false);
    mix.black = json.value(kBlack).toBool(false);
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        if (!kKnown.contains(it.key()))
            mix.unknown.insert(it.key(), it.value());
    }
    return mix;
}

namespace Mix {

QStringList channels()
{
    return { kBackground, kContent, kAnnouncements, kSafety, kBlack };
}

bool isChannel(const QString &channel)
{
    return channels().contains(channel);
}

bool isShown(const ProgramMix &mix, const QString &channel)
{
    if (channel == kBackground)
        return !mix.background.cleared;
    if (channel == kContent)
        return !mix.content.cleared;
    if (channel == kAnnouncements)
        return mix.overlay.announcements;
    if (channel == kSafety)
        return mix.safety;
    if (channel == kBlack)
        return mix.black;
    return false;
}

ProgramMix withChannel(ProgramMix mix, const QString &channel, bool shown)
{
    if (channel == kBackground)
        mix.background.cleared = !shown;
    else if (channel == kContent)
        mix.content.cleared = !shown;
    else if (channel == kAnnouncements)
        mix.overlay.announcements = shown;
    else if (channel == kSafety)
        mix.safety = shown;
    else if (channel == kBlack)
        mix.black = shown;
    return mix;
}

ProgramMix clearedAll(ProgramMix mix)
{
    mix.content.cleared = true;
    mix.background.cleared = true;
    mix.overlay.announcements = false;
    mix.safety = false;
    mix.black = false;
    return mix;
}

ProgramMix pinned(ProgramMix mix, const QString &mediaId)
{
    if (mediaId.isEmpty())
        return unpinned(mix);
    mix.background.mode = QStringLiteral("pinned");
    mix.background.mediaId = mediaId;
    mix.background.cleared = false;
    return mix;
}

ProgramMix unpinned(ProgramMix mix)
{
    mix.background.mode = QStringLiteral("slide");
    mix.background.mediaId.clear();
    return mix;
}

ProgramMix after(ProgramMix mix, Event event)
{
    switch (event) {
    case Event::SlideChanged:
        mix.content.cleared = false;
        break;
    case Event::ProgramApplied:
        if (!mix.background.isPinned())
            mix.background.cleared = false;
        break;
    case Event::ServiceOpened:
        mix = ProgramMix();
        break;
    }
    return mix;
}

QStringList summary(const ProgramMix &mix)
{
    QStringList parts;
    if (mix.black)
        parts << tr("noir");
    if (mix.safety)
        parts << tr("sécurité");
    if (mix.background.isPinned())
        parts << tr("fond épinglé");
    if (mix.content.cleared)
        parts << tr("texte effacé");
    if (mix.background.cleared)
        parts << tr("média effacé");
    if (mix.overlay.announcements)
        parts << tr("annonces");
    return parts;
}

} // namespace Mix

} // namespace lyne
