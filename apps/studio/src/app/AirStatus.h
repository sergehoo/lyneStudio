#pragma once

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

namespace lyne {

// Les trois réalités que la régie ne doit jamais confondre :
//   - ce qui est AU PROGRAMME : la diapositive que l'opérateur a envoyée ;
//   - ce que montre réellement la SALLE : la sortie Assemblée, quand le moteur a confirmé son affichage ;
//   - la diffusion en ligne (STREAMING), lue auprès de l'encodeur, sans rapport avec la projection.
// « EN DIRECT » n'existe que si les deux premières sont vraies ensemble. Tout ce que l'interface en dit —
// étiquettes du déroulé et des vignettes, moniteurs, puces, barre d'état, télécommande — vient d'ici, et de
// nulle part ailleurs.

// Une scène (LIVE ou PREVIEW) en mots : sa base et ses superpositions allumées.
struct AirScene
{
    QString base;             // « Caméra « Ogah » », « Diapo « Chant — Couplet 1 » » ; vide : rien
    QString kind = QStringLiteral("none");   // none | slide | video | image | camera | cleared
    QStringList overlays;     // « Bandeau », « PiP « x » »…
    int delivering = -1;      // base caméra : 1 des images arrivent, 0 aucune, -1 inconnu
    bool operator==(const AirScene &) const = default;
};

// Ce que l'on observe, à un instant.
struct AirInputs
{
    // Programme
    bool programLoaded = false;   // une diapositive a été envoyée au programme
    bool rehearsal = false;       // répétition : les sorties publiques ne bougent pas
    bool black = false;
    bool safety = false;
    qint64 programSince = 0;      // instant de l'envoi : identifie chaque passage au programme
    QString programTitle;         // « élément — diapositive »

    // Sorties d'écran : closed | opening | showing | lost (voir OutputController::stateKey)
    QString room = QStringLiteral("closed");
    QString roomScreen;
    QString roomDetail;           // phrase complète du contrôleur : mode d'affichage, refus de placement
    QString stage = QStringLiteral("closed");
    QString stageScreen;

    // Diffusion en ligne
    bool encoderLinked = false;
    bool encoderFailed = false;
    bool streamKnown = false;
    bool streamActive = false;
    bool simulator = false;
    QString streamTimecode;
    QString encoderName;
    // Scènes et signal (U2) : ce que disent les moniteurs et la barre d'état.
    AirScene live;
    AirScene preview;
    qreal roomRate = -1;      // images par seconde rendues par la sortie Salle ; -1 : non mesuré
    int roomLines = 0;        // hauteur de son image (1080…) ; 0 : inconnue

    bool operator==(const AirInputs &) const = default;
};

// Ce que l'on en dit. Les « tons » sont des clés de couleur (voir Theme.tone) :
// dim, ok, warn, error, live, preview, stream, hold.
struct AirView
{
    QString program;          // none | rehearsal | program | live
    QString programBadge;     // EN ATTENTE | RÉPÉTITION | AU PROGRAMME | EN DIRECT
    QString programNote;      // pourquoi ce n'est pas « en direct » : sortie fermée, écran déconnecté…
    QString programTone;
    QString programCaption;   // la phrase entière, sous le moniteur

    QString room;             // closed | opening | showing | lost
    QString roomLabel;        // puce SALLE
    QString roomText;         // barre d'état
    QString roomHint;
    QString roomTone;
    bool roomFilled = false;

    QString stage;
    QString stageText;
    QString stageTone;

    QString stream;           // unlinked | failed | unknown | idle | live
    QString streamLabel;      // puce STREAMING
    QString streamText;       // barre d'état
    QString streamHint;
    QString streamTone;
    bool streamFilled = false;
    // Une seule lecture des deux scènes (U2) : moniteurs, barre d'état.
    QString programSummary;   // « Caméra « Ogah » + Bandeau » ; « Rien au programme »
    QString previewSummary;
    QString antennaText;      // « ANTENNE : … → Salle : projection sur « HP 527sf » »
    QString programSignal;    // SIGNAL ACTIF 1080p30 | IMAGE FIXE 1080p | AUCUN SIGNAL | NOIR | SÉCURITÉ
    QString programSignalTone;
    QString programSignalHint;
    QString previewSignal;    // SIGNAL ACTIF | VIDÉO | IMAGE FIXE | AUCUN SIGNAL | CAMÉRA
    QString previewSignalTone;
    QString previewSignalHint;

    bool operator==(const AirView &) const = default;
};

class AirStatus : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString program READ program NOTIFY changed)
    Q_PROPERTY(bool live READ isLive NOTIFY changed)
    Q_PROPERTY(QString programBadge READ programBadge NOTIFY changed)
    Q_PROPERTY(QString programNote READ programNote NOTIFY changed)
    Q_PROPERTY(QString programTone READ programTone NOTIFY changed)
    Q_PROPERTY(QString programCaption READ programCaption NOTIFY changed)
    Q_PROPERTY(QString room READ room NOTIFY changed)
    Q_PROPERTY(bool roomShowing READ isRoomShowing NOTIFY changed)
    Q_PROPERTY(QString roomLabel READ roomLabel NOTIFY changed)
    Q_PROPERTY(QString roomText READ roomText NOTIFY changed)
    Q_PROPERTY(QString roomHint READ roomHint NOTIFY changed)
    Q_PROPERTY(QString roomTone READ roomTone NOTIFY changed)
    Q_PROPERTY(bool roomFilled READ isRoomFilled NOTIFY changed)
    Q_PROPERTY(QString stage READ stage NOTIFY changed)
    Q_PROPERTY(QString stageText READ stageText NOTIFY changed)
    Q_PROPERTY(QString stageTone READ stageTone NOTIFY changed)
    Q_PROPERTY(QString stream READ stream NOTIFY changed)
    Q_PROPERTY(QString streamLabel READ streamLabel NOTIFY changed)
    Q_PROPERTY(QString streamText READ streamText NOTIFY changed)
    Q_PROPERTY(QString streamHint READ streamHint NOTIFY changed)
    Q_PROPERTY(QString streamTone READ streamTone NOTIFY changed)
    Q_PROPERTY(bool streamFilled READ isStreamFilled NOTIFY changed)
    Q_PROPERTY(QString programSummary READ programSummary NOTIFY changed)
    Q_PROPERTY(QString previewSummary READ previewSummary NOTIFY changed)
    Q_PROPERTY(QString antennaText READ antennaText NOTIFY changed)
    Q_PROPERTY(QString programSignal READ programSignal NOTIFY changed)
    Q_PROPERTY(QString programSignalTone READ programSignalTone NOTIFY changed)
    Q_PROPERTY(QString programSignalHint READ programSignalHint NOTIFY changed)
    Q_PROPERTY(QString previewSignal READ previewSignal NOTIFY changed)
    Q_PROPERTY(QString previewSignalTone READ previewSignalTone NOTIFY changed)
    Q_PROPERTY(QString previewSignalHint READ previewSignalHint NOTIFY changed)

public:
    using Source = std::function<AirInputs()>;

    // `source` relève l'état réel (session de direct, sorties, encodeur) ; refresh() le relit.
    explicit AirStatus(Source source, QObject *parent = nullptr);

    // La règle elle-même, sans état : ce que l'on dit de ce que l'on observe.
    static AirView evaluate(const AirInputs &inputs);

    const AirInputs &inputs() const { return m_inputs; }
    const AirView &view() const { return m_view; }

    QString program() const { return m_view.program; }
    bool isLive() const { return m_view.program == QLatin1String("live"); }
    QString programBadge() const { return m_view.programBadge; }
    QString programNote() const { return m_view.programNote; }
    QString programTone() const { return m_view.programTone; }
    QString programCaption() const { return m_view.programCaption; }
    QString room() const { return m_view.room; }
    bool isRoomShowing() const { return m_view.room == QLatin1String("showing"); }
    QString roomLabel() const { return m_view.roomLabel; }
    QString roomText() const { return m_view.roomText; }
    QString roomHint() const { return m_view.roomHint; }
    QString roomTone() const { return m_view.roomTone; }
    bool isRoomFilled() const { return m_view.roomFilled; }
    QString stage() const { return m_view.stage; }
    QString stageText() const { return m_view.stageText; }
    QString stageTone() const { return m_view.stageTone; }
    QString stream() const { return m_view.stream; }
    QString streamLabel() const { return m_view.streamLabel; }
    QString streamText() const { return m_view.streamText; }
    QString streamHint() const { return m_view.streamHint; }
    QString streamTone() const { return m_view.streamTone; }
    bool isStreamFilled() const { return m_view.streamFilled; }
    QString programSummary() const { return m_view.programSummary; }
    QString previewSummary() const { return m_view.previewSummary; }
    QString antennaText() const { return m_view.antennaText; }
    QString programSignal() const { return m_view.programSignal; }
    QString programSignalTone() const { return m_view.programSignalTone; }
    QString programSignalHint() const { return m_view.programSignalHint; }
    QString previewSignal() const { return m_view.previewSignal; }
    QString previewSignalTone() const { return m_view.previewSignalTone; }
    QString previewSignalHint() const { return m_view.previewSignalHint; }

    // Pour la télécommande : des clés, que chaque appareil traduit dans sa langue.
    QJsonObject remoteState() const;

public slots:
    void refresh();

signals:
    void changed();
    // Un changement que l'opérateur doit voir passer : la salle ne voit plus, ou voit de nouveau, le programme.
    void notice(const QString &level, const QString &text);

private:
    void announce(const AirInputs &before, const AirView &old);

    Source m_source;
    AirInputs m_inputs;
    AirView m_view;
    bool m_primed = false;
};

} // namespace lyne
