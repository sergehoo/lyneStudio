#include "presentation/ProgramMix.h"

#include <QCoreApplication>
#include <QJsonArray>

#include <cmath>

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
const QString kTicker = QStringLiteral("ticker");
const QString kBand = QStringLiteral("band");
const QString kPip = QStringLiteral("pip");
const QString kBlack = QStringLiteral("black");
const QStringList kKnown { kBackground, kContent, QStringLiteral("overlay"), kBand, kPip, kTicker, kSafety, kBlack };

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
    if (!background.cameraId.isEmpty())
        backgroundJson.insert(QStringLiteral("cameraId"), background.cameraId);
    json.insert(kBackground, backgroundJson);
    json.insert(kContent, QJsonObject { { QStringLiteral("cleared"), content.cleared } });
    json.insert(QStringLiteral("overlay"), QJsonObject { { kAnnouncements, overlay.announcements } });
    json.insert(kTicker, QJsonObject {
        { QStringLiteral("shown"), ticker.shown }, { QStringLiteral("messages"), QJsonArray::fromStringList(ticker.messages) },
        { QStringLiteral("speed"), ticker.speed }, { QStringLiteral("position"), ticker.position }, { QStringLiteral("size"), ticker.size },
        { QStringLiteral("color"), ticker.color }, { QStringLiteral("background"), ticker.background },
        { QStringLiteral("backgroundOpacity"), ticker.backgroundOpacity } });
    json.insert(kPip, QJsonObject { { QStringLiteral("shown"), pip.shown }, { QStringLiteral("mediaId"), pip.mediaId },
                                    { QStringLiteral("cameraId"), pip.cameraId },
                                    { QStringLiteral("audio"), pip.audio }, { QStringLiteral("volume"), pip.volume },
                                    { QStringLiteral("rect"), QJsonObject { { QStringLiteral("x"), pip.x }, { QStringLiteral("y"), pip.y },
                                                                            { QStringLiteral("w"), pip.w }, { QStringLiteral("h"), pip.h } } } });
    json.insert(kBand, QJsonObject { { QStringLiteral("shown"), band.shown }, { QStringLiteral("itemId"), band.itemId },
                                     { QStringLiteral("slide"), band.slide } });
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
    mix.background.cameraId = background.value(QStringLiteral("cameraId")).toString();
    mix.content.cleared = json.value(kContent).toObject().value(QStringLiteral("cleared")).toBool(false);
    mix.overlay.announcements = json.value(QStringLiteral("overlay")).toObject().value(kAnnouncements).toBool(false);
    const QJsonObject ticker = json.value(kTicker).toObject();
    for (const QJsonValue &message : ticker.value(QStringLiteral("messages")).toArray()) {
        if (!message.toString().trimmed().isEmpty())
            mix.ticker.messages << message.toString().trimmed();
    }
    mix.ticker.shown = ticker.value(QStringLiteral("shown")).toBool(false) && !mix.ticker.messages.isEmpty();
    mix.ticker.speed = qBound(20.0, ticker.value(QStringLiteral("speed")).toDouble(120), 800.0);
    mix.ticker.position = ticker.value(QStringLiteral("position")).toString() == QLatin1String("top") ? QStringLiteral("top") : QStringLiteral("bottom");
    mix.ticker.size = qBound(16, ticker.value(QStringLiteral("size")).toInt(44), 160);
    mix.ticker.color = ticker.value(QStringLiteral("color")).toString(QStringLiteral("#ffffff"));
    mix.ticker.background = ticker.value(QStringLiteral("background")).toString(QStringLiteral("#000000"));
    mix.ticker.backgroundOpacity = qBound(0.0, ticker.value(QStringLiteral("backgroundOpacity")).toDouble(0.65), 1.0);
    const QJsonObject pip = json.value(kPip).toObject();
    const QJsonObject rect = pip.value(QStringLiteral("rect")).toObject();
    mix.pip.mediaId = pip.value(QStringLiteral("mediaId")).toString();
    mix.pip.cameraId = mix.pip.mediaId.isEmpty() ? pip.value(QStringLiteral("cameraId")).toString() : QString();
    mix.pip.shown = pip.value(QStringLiteral("shown")).toBool(false) && (!mix.pip.mediaId.isEmpty() || !mix.pip.cameraId.isEmpty());
    mix.pip.audio = pip.value(QStringLiteral("audio")).toBool(false);
    mix.pip.volume = qBound(0.0, pip.value(QStringLiteral("volume")).toDouble(1.0), 1.0);
    mix.pip = Mix::withPipRect(mix.pip, rect.value(QStringLiteral("x")).toDouble(0.64), rect.value(QStringLiteral("y")).toDouble(0.06),
                               rect.value(QStringLiteral("w")).toDouble(0.3), rect.value(QStringLiteral("h")).toDouble(0.3));
    const QJsonObject band = json.value(kBand).toObject();
    mix.band.itemId = band.value(QStringLiteral("itemId")).toString();
    mix.band.slide = qMax(0, band.value(QStringLiteral("slide")).toInt(0));
    mix.band.shown = band.value(QStringLiteral("shown")).toBool(false) && !mix.band.itemId.isEmpty();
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
    return { kBackground, kPip, kContent, kBand, kTicker, kAnnouncements, kSafety, kBlack };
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
    if (channel == kBand)
        return mix.band.shown;
    if (channel == kPip)
        return mix.pip.shown;
    if (channel == kTicker)
        return mix.ticker.shown;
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
    else if (channel == kBand)
        mix.band.shown = shown && !mix.band.itemId.isEmpty();
    else if (channel == kPip)
        mix.pip.shown = shown && (!mix.pip.mediaId.isEmpty() || !mix.pip.cameraId.isEmpty());
    else if (channel == kTicker)
        mix.ticker.shown = shown && !mix.ticker.messages.isEmpty();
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
    mix.band.shown = false;
    mix.pip.shown = false;
    mix.ticker.shown = false;
    mix.safety = false;
    mix.black = false;
    return mix;
}

ProgramMix::Pip withPipRect(ProgramMix::Pip pip, double x, double y, double w, double h)
{
    // Un cadre lisible (au moins 5 % de l'image), entièrement dans l'image.
    pip.w = qBound(0.05, std::isfinite(w) ? w : 0.3, 1.0);
    pip.h = qBound(0.05, std::isfinite(h) ? h : 0.3, 1.0);
    pip.x = qBound(0.0, std::isfinite(x) ? x : 0.64, 1.0 - pip.w);
    pip.y = qBound(0.0, std::isfinite(y) ? y : 0.06, 1.0 - pip.h);
    return pip;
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
        mix.background.cameraId.clear();   // une diapositive envoyée remplace la caméra en base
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
    if (!mix.background.cameraId.isEmpty())
        parts << tr("caméra en base");
    if (mix.content.cleared)
        parts << tr("texte effacé");
    if (mix.background.cleared)
        parts << tr("média effacé");
    if (mix.pip.shown)
        parts << tr("incrustation");
    if (mix.band.shown)
        parts << tr("bandeau");
    if (mix.ticker.shown)
        parts << tr("bande défilante");
    if (mix.overlay.announcements)
        parts << tr("annonces");
    return parts;
}

} // namespace Mix

} // namespace lyne
