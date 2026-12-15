#include "presentation/Scene.h"

#include "presentation/ProgramMix.h"

#include <QJsonArray>
#include <QSet>

#include <algorithm>

namespace lyne {

namespace {

const QString kNone = QStringLiteral("none");
const QString kSlide = QStringLiteral("slide");
const QString kMedia = QStringLiteral("media");
const QString kCamera = QStringLiteral("camera");
const QString kPip = QStringLiteral("pip");
const QString kLogo = QStringLiteral("logo");
const QString kBand = QStringLiteral("band");
const QString kTitle = QStringLiteral("title");
const QString kTicker = QStringLiteral("ticker");
const QString kAnnouncement = QStringLiteral("announcement");

QString kindName(SceneBase::Kind kind)
{
    switch (kind) {
    case SceneBase::Kind::Slide: return kSlide;
    case SceneBase::Kind::Media: return kMedia;
    case SceneBase::Kind::Camera: return kCamera;
    case SceneBase::Kind::None: break;
    }
    return kNone;
}

// Un cadre relatif à l'image (0 à 1), ramené dedans, d'une taille minimale lisible.
QJsonObject boundedRect(const QJsonObject &rect, const QJsonObject &fallback, double minSize)
{
    const double w = qBound(minSize, rect.value(QStringLiteral("w")).toDouble(fallback.value(QStringLiteral("w")).toDouble()), 1.0);
    const double h = qBound(minSize, rect.value(QStringLiteral("h")).toDouble(fallback.value(QStringLiteral("h")).toDouble()), 1.0);
    const double x = qBound(0.0, rect.value(QStringLiteral("x")).toDouble(fallback.value(QStringLiteral("x")).toDouble()), 1.0 - w);
    const double y = qBound(0.0, rect.value(QStringLiteral("y")).toDouble(fallback.value(QStringLiteral("y")).toDouble()), 1.0 - h);
    return { { QStringLiteral("x"), x }, { QStringLiteral("y"), y }, { QStringLiteral("w"), w }, { QStringLiteral("h"), h } };
}

QJsonObject rect(double x, double y, double w, double h)
{
    return { { QStringLiteral("x"), x }, { QStringLiteral("y"), y }, { QStringLiteral("w"), w }, { QStringLiteral("h"), h } };
}

std::optional<LayerClass> classOf(const QString &kind)
{
    if (kind == kPip || kind == kLogo)
        return LayerClass::Picture;
    if (kind == kBand || kind == kTitle)
        return LayerClass::OverlayText;
    if (kind == kTicker)
        return LayerClass::Ticker;
    if (kind == kAnnouncement)
        return LayerClass::Announcements;
    return std::nullopt;
}

qsizetype indexOf(const QList<SceneOverlay> &overlays, const QString &id)
{
    for (qsizetype i = 0; i < overlays.size(); ++i) {
        if (overlays.at(i).id == id)
            return i;
    }
    return -1;
}

} // namespace

// --- Piste 1 --------------------------------------------------------------------------------------------------------

bool SceneBase::isValid() const
{
    switch (kind) {
    case Kind::None: return true;
    case Kind::Slide: return !itemId.isEmpty() && slide >= 0;
    case Kind::Media: return !mediaId.isEmpty();
    case Kind::Camera: return !deviceId.isEmpty();
    }
    return false;
}

QJsonObject SceneBase::toJson() const
{
    QJsonObject json { { QStringLiteral("kind"), kindName(kind) } };
    if (kind == Kind::Slide) {
        json.insert(QStringLiteral("itemId"), itemId);
        json.insert(QStringLiteral("slide"), slide);
    } else if (kind == Kind::Media) {
        json.insert(QStringLiteral("mediaId"), mediaId);
        json.insert(QStringLiteral("loop"), loop);
    } else if (kind == Kind::Camera) {
        json.insert(QStringLiteral("deviceId"), deviceId);
    }
    return json;
}

SceneBase SceneBase::fromJson(const QJsonObject &json)
{
    SceneBase base;
    const QString kind = json.value(QStringLiteral("kind")).toString();
    if (kind == kSlide) {
        base.kind = Kind::Slide;
        base.itemId = json.value(QStringLiteral("itemId")).toString();
        base.slide = qMax(0, json.value(QStringLiteral("slide")).toInt(0));
    } else if (kind == kMedia) {
        base.kind = Kind::Media;
        base.mediaId = json.value(QStringLiteral("mediaId")).toString();
        base.loop = json.value(QStringLiteral("loop")).toBool(true);
    } else if (kind == kCamera) {
        base.kind = Kind::Camera;
        base.deviceId = json.value(QStringLiteral("deviceId")).toString();
    }
    return base.isValid() ? base : SceneBase {};
}

// --- Piste 2 --------------------------------------------------------------------------------------------------------

QJsonObject SceneOverlay::toJson() const
{
    return { { QStringLiteral("id"), id }, { QStringLiteral("kind"), kind }, { QStringLiteral("on"), on },
             { QStringLiteral("params"), params } };
}

SceneOverlay SceneOverlay::fromJson(const QJsonObject &json)
{
    SceneOverlay overlay;
    overlay.id = json.value(QStringLiteral("id")).toString().trimmed();
    overlay.kind = json.value(QStringLiteral("kind")).toString();
    overlay.on = json.value(QStringLiteral("on")).toBool(false);
    overlay.params = json.value(QStringLiteral("params")).toObject();
    return overlay;
}

// --- Scène et programme ---------------------------------------------------------------------------------------------

const SceneOverlay *Scene::overlay(const QString &id) const
{
    const qsizetype index = indexOf(overlays, id);
    return index < 0 ? nullptr : &overlays.at(index);
}

QJsonObject Scene::toJson() const
{
    QJsonObject json = unknown;
    QJsonArray list;
    for (const SceneOverlay &overlay : overlays)
        list.append(overlay.toJson());
    json.insert(QStringLiteral("base"), base.toJson());
    json.insert(QStringLiteral("pinnedBackground"), pinnedBackground);
    json.insert(QStringLiteral("textCleared"), textCleared);
    json.insert(QStringLiteral("mediaCleared"), mediaCleared);
    json.insert(QStringLiteral("overlays"), list);
    return json;
}

Scene Scene::fromJson(const QJsonObject &json)
{
    Scene scene;
    scene.base = SceneBase::fromJson(json.value(QStringLiteral("base")).toObject());
    scene.pinnedBackground = json.value(QStringLiteral("pinnedBackground")).toString();
    scene.textCleared = json.value(QStringLiteral("textCleared")).toBool(false);
    scene.mediaCleared = json.value(QStringLiteral("mediaCleared")).toBool(false);
    QSet<QString> seen;
    for (const QJsonValue &value : json.value(QStringLiteral("overlays")).toArray()) {
        SceneOverlay overlay = SceneOverlay::fromJson(value.toObject());
        if (overlay.id.isEmpty() || seen.contains(overlay.id))
            continue;                                   // sans identifiant ou en double : ignorée
        seen.insert(overlay.id);
        if (classOf(overlay.kind)) {
            overlay = Scenes::normalized(overlay);
            if (!Scenes::accepts(overlay))
                overlay.on = false;                    // gardée (ses réglages), mais pas dessinée
        }
        scene.overlays.append(overlay);
    }
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        static const QStringList known { QStringLiteral("base"), QStringLiteral("pinnedBackground"), QStringLiteral("textCleared"),
                                         QStringLiteral("mediaCleared"), QStringLiteral("overlays") };
        if (!known.contains(it.key()))
            scene.unknown.insert(it.key(), it.value());
    }
    return scene;
}

QJsonObject Program::toJson() const
{
    QJsonObject json = unknown;
    json.insert(QStringLiteral("version"), 2);
    json.insert(QStringLiteral("scene"), scene.toJson());
    json.insert(QStringLiteral("safety"), safety);
    json.insert(QStringLiteral("black"), black);
    return json;
}

Program Program::fromJson(const QJsonObject &json)
{
    Program program;
    if (!json.contains(QStringLiteral("scene"))) {
        // Ancien format des canaux : la scène s'en déduit, la base sera rendue depuis la position enregistrée.
        const ProgramMix mix = ProgramMix::fromJson(json);
        program.scene = Scenes::fromMix(mix);
        program.safety = mix.safety;
        program.black = mix.black;
        program.unknown = mix.unknown;
        return program;
    }
    program.scene = Scene::fromJson(json.value(QStringLiteral("scene")).toObject());
    program.safety = json.value(QStringLiteral("safety")).toBool(false);
    program.black = json.value(QStringLiteral("black")).toBool(false);
    for (auto it = json.constBegin(); it != json.constEnd(); ++it) {
        static const QStringList known { QStringLiteral("version"), QStringLiteral("scene"), QStringLiteral("safety"), QStringLiteral("black") };
        if (!known.contains(it.key()))
            program.unknown.insert(it.key(), it.value());
    }
    return program;
}

namespace Scenes {

QStringList overlayKinds()
{
    return { kPip, kLogo, kBand, kTitle, kTicker, kAnnouncement };
}

bool isText(LayerClass layerClass)
{
    return layerClass == LayerClass::BaseText || layerClass == LayerClass::OverlayText || layerClass == LayerClass::Ticker
           || layerClass == LayerClass::Announcements;
}

bool isMedia(LayerClass layerClass)
{
    return layerClass == LayerClass::BaseMedia || layerClass == LayerClass::Picture;
}

// --- Ordre des calques ----------------------------------------------------------------------------------------------

QList<Layer> stack(const Scene &scene)
{
    QList<Layer> layers;
    const SceneBase::Kind kind = scene.base.kind;
    const bool fills = kind == SceneBase::Kind::Media || kind == SceneBase::Kind::Camera;
    if (!scene.mediaCleared) {
        if (fills)
            layers.append({ QStringLiteral("base-media"), kindName(kind), LayerClass::BaseMedia });
        else if (!scene.pinnedBackground.isEmpty())
            layers.append({ QStringLiteral("base-media"), QStringLiteral("pinned"), LayerClass::BaseMedia });
        else if (kind == SceneBase::Kind::Slide)
            layers.append({ QStringLiteral("base-media"), kSlide, LayerClass::BaseMedia });
    }
    if (kind == SceneBase::Kind::Slide && !scene.textCleared)
        layers.append({ QStringLiteral("base-text"), kSlide, LayerClass::BaseText });
    for (const SceneOverlay &overlay : scene.overlays) {
        const std::optional<LayerClass> layerClass = classOf(overlay.kind);
        if (overlay.on && layerClass)
            layers.append({ overlay.id, overlay.kind, *layerClass });
    }
    // Tri stable par classe : à l'intérieur d'une classe, la base d'abord, puis l'ordre de la Piste 2.
    std::stable_sort(layers.begin(), layers.end(), [](const Layer &a, const Layer &b) { return a.layerClass < b.layerClass; });
    return layers;
}

QList<Layer> stack(const Program &program)
{
    QList<Layer> layers = stack(program.scene);
    if (program.safety)
        layers.append({ QStringLiteral("safety"), QStringLiteral("safety"), LayerClass::Safety });
    if (program.black)
        layers.append({ QStringLiteral("black"), QStringLiteral("black"), LayerClass::Black });
    return layers;
}

// --- Superpositions : contrôle et bornes ----------------------------------------------------------------------------

bool accepts(const SceneOverlay &overlay, QString *why)
{
    auto refuse = [why](const QString &reason) {
        if (why)
            *why = reason;
        return false;
    };
    if (overlay.id.trimmed().isEmpty())
        return refuse(QStringLiteral("La superposition n'a pas d'identifiant."));
    if (!classOf(overlay.kind))
        return refuse(QStringLiteral("Type de superposition inconnu : « %1 ».").arg(overlay.kind));
    const QJsonObject &params = overlay.params;
    if (overlay.kind == kPip) {
        const QJsonObject source = params.value(QStringLiteral("source")).toObject();
        const QString sourceKind = source.value(QStringLiteral("kind")).toString();
        const bool media = sourceKind == kMedia && !source.value(QStringLiteral("mediaId")).toString().isEmpty();
        const bool camera = sourceKind == kCamera && !source.value(QStringLiteral("deviceId")).toString().isEmpty();
        if (!media && !camera)
            return refuse(QStringLiteral("L'incrustation n'a pas de source : choisissez un média ou une caméra."));
    } else if (overlay.kind == kLogo) {
        if (params.value(QStringLiteral("mediaId")).toString().isEmpty())
            return refuse(QStringLiteral("Le logo n'a pas d'image."));
    } else if (overlay.kind == kBand) {
        if (params.value(QStringLiteral("itemId")).toString().isEmpty() && params.value(QStringLiteral("text")).toString().trimmed().isEmpty())
            return refuse(QStringLiteral("Le bandeau n'a ni verset, ni élément, ni texte."));
    } else if (overlay.kind == kTitle) {
        if (params.value(QStringLiteral("itemId")).toString().isEmpty())
            return refuse(QStringLiteral("Le titre animé n'a pas d'élément."));
    } else if (overlay.kind == kTicker) {
        if (overlay.on && params.value(QStringLiteral("messages")).toArray().isEmpty())
            return refuse(QStringLiteral("Bande défilante : aucun message à faire défiler."));
    }
    return true;
}

SceneOverlay normalized(SceneOverlay overlay)
{
    overlay.id = overlay.id.trimmed();
    QJsonObject &params = overlay.params;
    if (overlay.kind == kPip) {
        params.insert(QStringLiteral("rect"), boundedRect(params.value(QStringLiteral("rect")).toObject(), rect(0.64, 0.06, 0.3, 0.3), 0.05));
    } else if (overlay.kind == kLogo) {
        params.insert(QStringLiteral("rect"), boundedRect(params.value(QStringLiteral("rect")).toObject(), rect(0.86, 0.04, 0.1, 0.1), 0.02));
    } else if (overlay.kind == kBand) {
        if (params.contains(QStringLiteral("slide")))
            params.insert(QStringLiteral("slide"), qMax(0, params.value(QStringLiteral("slide")).toInt(0)));
    } else if (overlay.kind == kTicker) {
        // Mêmes bornes que le canal de la bande défilante ; les réglages inconnus restent.
        QJsonObject asChannel = params;
        asChannel.insert(QStringLiteral("shown"), overlay.on);
        const ProgramMix::Ticker ticker = ProgramMix::fromJson({ { kTicker, asChannel } }).ticker;
        params.insert(QStringLiteral("messages"), QJsonArray::fromStringList(ticker.messages));
        params.insert(QStringLiteral("speed"), ticker.speed);
        params.insert(QStringLiteral("position"), ticker.position);
        params.insert(QStringLiteral("size"), ticker.size);
        params.insert(QStringLiteral("color"), ticker.color);
        params.insert(QStringLiteral("background"), ticker.background);
        params.insert(QStringLiteral("backgroundOpacity"), ticker.backgroundOpacity);
        params.remove(QStringLiteral("shown"));
    }
    return overlay;
}

// --- Gestes ---------------------------------------------------------------------------------------------------------

Scene withBase(Scene scene, const SceneBase &base)
{
    if (!base.isValid())
        return scene;
    scene.base = base;
    scene.textCleared = false;
    scene.mediaCleared = false;
    return scene;
}

Scene withOverlay(Scene scene, const SceneOverlay &overlay)
{
    const SceneOverlay checked = normalized(overlay);
    if (!accepts(checked))
        return scene;
    const qsizetype index = indexOf(scene.overlays, checked.id);
    if (index < 0)
        scene.overlays.append(checked);
    else
        scene.overlays[index] = checked;
    return scene;
}

Scene toggled(Scene scene, const QString &id, bool on)
{
    const qsizetype index = indexOf(scene.overlays, id);
    if (index < 0 || !classOf(scene.overlays.at(index).kind))
        return scene;
    SceneOverlay overlay = scene.overlays.at(index);
    overlay.on = on;
    return withOverlay(scene, overlay);
}

Scene without(Scene scene, const QString &id)
{
    const qsizetype index = indexOf(scene.overlays, id);
    if (index >= 0)
        scene.overlays.removeAt(index);
    return scene;
}

Scene cleared(Scene scene, const QString &layer)
{
    if (layer == QLatin1String("text")) {
        scene.textCleared = true;
    } else if (layer == QLatin1String("media")) {
        scene.mediaCleared = true;
    } else if (layer == QLatin1String("base")) {
        scene.base = {};
        scene.textCleared = false;
        scene.mediaCleared = false;
    } else if (layer == QLatin1String("all")) {
        scene = clearedAll(scene);
    } else {
        scene = toggled(scene, layer, false);
    }
    return scene;
}

Scene clearedAll(Scene scene)
{
    scene.textCleared = true;
    scene.mediaCleared = true;
    for (SceneOverlay &overlay : scene.overlays)
        overlay.on = false;
    return scene;
}

Scene composed(const Scene &live, const SceneChanges &changes)
{
    Scene scene = live;
    if (changes.base)
        scene = withBase(scene, *changes.base);
    for (const SceneOverlay &overlay : changes.overlays)
        scene = withOverlay(scene, overlay);
    return scene;
}

SceneChanges preparedBase(SceneChanges changes, const SceneBase &base)
{
    if (base.isValid())
        changes.base = base;
    return changes;
}

SceneChanges preparedOverlay(SceneChanges changes, const SceneOverlay &overlay)
{
    const SceneOverlay checked = normalized(overlay);
    if (!accepts(checked))
        return changes;
    const qsizetype index = indexOf(changes.overlays, checked.id);
    if (index < 0)
        changes.overlays.append(checked);
    else
        changes.overlays[index] = checked;
    return changes;
}

bool Diff::isEmpty() const
{
    return !baseChanged && !textChanged && !mediaChanged && turnedOn.isEmpty() && turnedOff.isEmpty() && retuned.isEmpty();
}

Diff diff(const Scene &before, const Scene &after)
{
    Diff result;
    result.baseChanged = before.base != after.base;
    result.textChanged = before.textCleared != after.textCleared;
    result.mediaChanged = before.mediaCleared != after.mediaCleared || before.pinnedBackground != after.pinnedBackground;
    for (const SceneOverlay &overlay : after.overlays) {
        const SceneOverlay *previous = before.overlay(overlay.id);
        const bool wasOn = previous && previous->on;
        if (overlay.on && !wasOn)
            result.turnedOn << overlay.id;
        else if (overlay.on && wasOn && (previous->params != overlay.params || previous->kind != overlay.kind))
            result.retuned << overlay.id;
    }
    for (const SceneOverlay &overlay : before.overlays) {
        const SceneOverlay *next = after.overlay(overlay.id);
        if (overlay.on && !(next && next->on))
            result.turnedOff << overlay.id;
    }
    return result;
}

Scene fromMix(const ProgramMix &mix, const SceneBase &base)
{
    Scene scene;
    scene = withBase(scene, base);
    scene.pinnedBackground = mix.background.isPinned() ? mix.background.mediaId : QString();
    scene.textCleared = mix.content.cleared;
    scene.mediaCleared = mix.background.cleared;
    if (!mix.ticker.messages.isEmpty()) {
        const QJsonObject channel = mix.toJson().value(kTicker).toObject();
        SceneOverlay ticker { kTickerId, kTicker, mix.ticker.shown, channel };
        scene = withOverlay(scene, ticker);
    }
    if (!mix.pip.mediaId.isEmpty() || !mix.pip.cameraId.isEmpty()) {
        const QJsonObject source = mix.pip.cameraId.isEmpty()
                                       ? QJsonObject { { QStringLiteral("kind"), kMedia }, { QStringLiteral("mediaId"), mix.pip.mediaId } }
                                       : QJsonObject { { QStringLiteral("kind"), kCamera }, { QStringLiteral("deviceId"), mix.pip.cameraId } };
        scene = withOverlay(scene, { QStringLiteral("pip"), kPip, mix.pip.shown,
                                     { { QStringLiteral("source"), source }, { QStringLiteral("rect"), rect(mix.pip.x, mix.pip.y, mix.pip.w, mix.pip.h) } } });
    }
    if (!mix.band.itemId.isEmpty())
        scene = withOverlay(scene, { kBandId, kBand, mix.band.shown,
                                     { { QStringLiteral("itemId"), mix.band.itemId }, { QStringLiteral("slide"), mix.band.slide } } });
    if (mix.overlay.announcements)
        scene = withOverlay(scene, { kAnnouncementsId, kAnnouncement, true, {} });
    return scene;
}

Program clearedAll(Program program)
{
    program.scene = clearedAll(program.scene);
    program.safety = false;
    program.black = false;
    return program;
}

} // namespace Scenes

} // namespace lyne
