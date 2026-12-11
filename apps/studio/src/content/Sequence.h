#pragma once

#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>
#include <QVariantMap>

#include <functional>

namespace lyne {

// Séquence de montage d'un élément du déroulé : une règle temporelle commune et des pistes superposées.
// La piste 0 est dessinée en premier (tout en bas) ; chaque piste suivante passe par-dessus. Le déroulé reste
// le conducteur : une séquence se joue quand l'opérateur l'envoie, et ne fait passer à l'élément suivant que
// si sa règle de fin le demande (« next »).
//
// Les temps sont en millisecondes. Positions et tailles sont des fractions de la scène de 1920 × 1080.

struct SequenceKeyframe {
    qint64 t = 0;        // depuis le début du clip
    double value = 0;
    bool operator==(const SequenceKeyframe &) const = default;
};

struct SequenceClip {
    QString id;
    QString kind;              // video | image | audio | text | title
    qint64 start = 0;          // sur la règle de la séquence
    qint64 duration = 5000;
    qint64 in = 0;             // point d'entrée dans le média (vidéo, son)
    QString mediaId;           // video | image | audio
    QString text;              // text | title
    QJsonObject style;         // texte : size, weight, color, align, font, italic ; titre : bandColor
    double x = 0, y = 0, w = 1, h = 1;
    QString fit = QStringLiteral("contain");   // contain | cover | stretch
    double zoom = 1.0;                         // recadrage : 1 à 4, la partie gardée grossit dans le cadre
    double focusX = 0.5, focusY = 0.5;         // quelle partie est gardée (0 à 1) quand le média dépasse
    double opacity = 1.0;
    double scale = 1.0;
    double volume = 1.0;
    qint64 fadeIn = 0;
    qint64 fadeOut = 0;
    bool loop = false;         // le média recommence dans la durée du clip
    QMap<QString, QList<SequenceKeyframe>> keyframes;   // opacity, scale, x, y, volume

    qint64 end() const { return start + duration; }
    bool isMedia() const { return kind == QLatin1String("video") || kind == QLatin1String("image") || kind == QLatin1String("audio"); }
    bool isTimed() const { return kind == QLatin1String("video") || kind == QLatin1String("audio"); }
    bool isTextual() const { return kind == QLatin1String("text") || kind == QLatin1String("title"); }
    bool operator==(const SequenceClip &) const = default;
};

struct SequenceTrack {
    QString id;
    QString kind;              // video | image | text | title | audio
    QString name;
    bool visible = true;
    bool muted = false;
    bool solo = false;
    bool locked = false;
    QList<SequenceClip> clips; // dans l'ordre du temps, sans chevauchement
    bool operator==(const SequenceTrack &) const = default;
};

struct SequenceMarker {
    QString id;
    qint64 t = 0;
    QString label;
    bool operator==(const SequenceMarker &) const = default;
};

struct Sequence {
    QList<SequenceTrack> tracks;
    QList<SequenceMarker> markers;
    bool loop = false;                        // la séquence entière recommence
    QString endAction = QStringLiteral("hold");   // hold (dernière image) | black | next (élément suivant)

    qint64 duration() const;                  // fin du dernier clip
    const SequenceTrack *track(const QString &id) const;
    SequenceTrack *track(const QString &id);
    // Le clip et sa piste ; nullptr s'il n'existe pas.
    const SequenceClip *clip(const QString &id, const SequenceTrack **owner = nullptr) const;
    SequenceClip *clip(const QString &id, SequenceTrack **owner = nullptr);
    bool anySolo() const;

    QJsonObject toJson() const;
    static Sequence fromJson(const QJsonObject &object);
    static Sequence withDefaultTracks();      // Vidéo, Images, Textes, Titres, Son
    bool operator==(const Sequence &) const = default;
};

// Ce que la bibliothèque sait d'un média : de quoi lire la source et borner un clip.
struct SequenceMediaInfo {
    QString kind;              // video | image | audio
    QString name;
    QString source;            // URL du fichier
    qint64 durationMs = 0;     // 0 : inconnue (image)
    bool missing = false;
};
using SequenceMediaLookup = std::function<SequenceMediaInfo(const QString &mediaId)>;

namespace SequenceOps {

QString trackKindLabel(const QString &kind);
QStringList trackKinds();
// Une piste de ce genre accepte-t-elle ce genre de clip ?
bool accepts(const QString &trackKind, const QString &clipKind);

// Aimantation : le temps le plus proche parmi 0, le curseur, les repères et les bords des clips (sauf `ignoreClip`),
// s'il est à moins de `threshold` ms ; sinon `t` lui-même.
qint64 snap(const Sequence &sequence, qint64 t, qint64 threshold, qint64 playhead, const QString &ignoreClip = {});

// Chaque opération rend vrai si elle a été faite ; sinon `error` dit pourquoi et la séquence n'a pas changé.
QString addTrack(Sequence &sequence, const QString &kind, QString *error = nullptr);
bool removeTrack(Sequence &sequence, const QString &trackId, QString *error = nullptr);
bool moveTrack(Sequence &sequence, const QString &trackId, int delta, QString *error = nullptr);   // +1 : plus haut (par-dessus)
bool setTrackFlag(Sequence &sequence, const QString &trackId, const QString &flag, bool on, QString *error = nullptr);
bool renameTrack(Sequence &sequence, const QString &trackId, const QString &name, QString *error = nullptr);

QString addClip(Sequence &sequence, const QString &trackId, SequenceClip clip, QString *error = nullptr);
bool moveClip(Sequence &sequence, const QString &clipId, qint64 start, const QString &trackId, QString *error = nullptr);
// Raccourcir ou prolonger par le début (le point d'entrée suit) ou par la fin. `mediaDuration` borne un média
// qui ne boucle pas (0 : sans borne connue).
bool trimClip(Sequence &sequence, const QString &clipId, const QString &edge, qint64 time, qint64 mediaDuration,
              QString *error = nullptr);
QString splitClip(Sequence &sequence, const QString &clipId, qint64 at, QString *error = nullptr);
QString duplicateClip(Sequence &sequence, const QString &clipId, QString *error = nullptr);
bool removeClip(Sequence &sequence, const QString &clipId, QString *error = nullptr);
// Réglages d'un clip : opacity, scale, volume, x, y, w, h, fit, zoom, focusX, focusY, fadeIn, fadeOut, loop, text, in, duration
// et style.<clé>.
bool setClipValue(Sequence &sequence, const QString &clipId, const QString &field, const QVariant &value, QString *error = nullptr);
bool setKeyframe(Sequence &sequence, const QString &clipId, const QString &property, qint64 t, double value,
                 QString *error = nullptr);
bool removeKeyframe(Sequence &sequence, const QString &clipId, const QString &property, qint64 t, QString *error = nullptr);
QString addMarker(Sequence &sequence, qint64 t, const QString &label);
bool removeMarker(Sequence &sequence, const QString &markerId, QString *error = nullptr);

QStringList keyframeProperties();
// Valeur d'une propriété d'un clip à un instant relatif au clip : images clés interpolées, sinon valeur fixe.
double valueAt(const SequenceClip &clip, const QString &property, qint64 local);

// Ce qui se voit et s'entend à l'instant `t`, de la piste du bas à celle du haut. Une ligne par clip actif :
// clipId, trackId, layer, kind, mediaId, source, missing, text, style, x, y, w, h, opacity, volume, fit,
// visible, audible, mediaTime (position dans le média), local (temps dans le clip).
QVariantList layersAt(const Sequence &sequence, qint64 t, const SequenceMediaLookup &lookup = {});

}  // namespace SequenceOps

}  // namespace lyne
