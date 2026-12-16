#pragma once

#include "core/VariantListModel.h"
#include "data/Model.h"
#include "presentation/ProgramMix.h"
#include "presentation/Scene.h"
#include "core/CameraDirectory.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>

namespace lyne {

class Library;
class MediaEngine;
class SequencePlayer;
class ServiceDocument;

// Session live : ce qui est à l'antenne, ce qui vient ensuite, ce que
// l'opérateur a sélectionné, et les sécurités d'affichage. Elle vit
// entièrement sur le poste ; ni le réseau ni le cloud n'interviennent.
//
// Trois repères distincts, jamais confondus :
//   - le PROGRAMME : ce que montrent les sorties publiques ;
//   - le POINTEUR  : la position de l'opérateur dans le déroulé. Hors
//     répétition, il est égal au programme ; en répétition, il se déplace
//     seul et les sorties publiques ne bougent pas ;
//   - la SÉLECTION : l'élément regardé ou édité, sans effet à l'antenne.
class LiveSession : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)

    Q_PROPERTY(bool serviceOpen READ isServiceOpen NOTIFY changed)
    Q_PROPERTY(QString serviceName READ serviceName NOTIFY changed)
    Q_PROPERTY(QString serviceStatus READ serviceStatus NOTIFY changed)
    Q_PROPERTY(QString serviceStatusLabel READ serviceStatusText NOTIFY changed)

    Q_PROPERTY(int liveItem READ liveItem NOTIFY changed)
    Q_PROPERTY(int liveSlide READ liveSlide NOTIFY changed)
    Q_PROPERTY(bool onAir READ isOnAir NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    Q_PROPERTY(QString liveItemTitle READ liveItemTitle NOTIFY changed)
    Q_PROPERTY(QString liveSlideLabel READ liveSlideLabel NOTIFY changed)
    Q_PROPERTY(QString nextLabel READ nextLabel NOTIFY changed)
    Q_PROPERTY(QString currentNotes READ currentNotes NOTIFY changed)

    Q_PROPERTY(QVariantMap programSlide READ programSlide NOTIFY changed)
    Q_PROPERTY(QVariantMap currentSlide READ currentSlide NOTIFY changed)
    Q_PROPERTY(QVariantMap nextSlide READ nextSlide NOTIFY changed)
    Q_PROPERTY(QVariantMap safetySlide READ safetySlide NOTIFY changed)
    Q_PROPERTY(qint64 programSince READ programSince NOTIFY changed)
    Q_PROPERTY(QStringList programWarnings READ programWarnings NOTIFY changed)
    // La diapositive au programme a été retouchée depuis son envoi : les retouches restent hors antenne
    // jusqu'à « Appliquer au direct » ou un nouvel « Envoyer en direct ».
    Q_PROPERTY(bool programPending READ isProgramPending NOTIFY changed)
    // Le clip au programme est arrivé à sa fin et ce qui est prévu est « noir » : le calque média est masqué.
    Q_PROPERTY(bool mediaEnded READ isMediaEnded NOTIFY changed)
    // Ce que fera la fin du clip au programme : hold, black ou next (vide sans média).
    Q_PROPERTY(QString mediaEndAction READ mediaEndAction NOTIFY changed)

    Q_PROPERTY(bool rehearsal READ isRehearsal WRITE setRehearsal NOTIFY changed)
    Q_PROPERTY(bool black READ isBlack NOTIFY changed)
    // Les canaux du programme : { background: { mode, cleared }, content: { cleared }, overlay: { announcements },
    // safety, black, shown: { canal: vrai si affiché } }.
    Q_PROPERTY(QVariantMap mix READ mixMap NOTIFY changed)
    // Le fond épinglé, prêt à dessiner (comme le fond d'une diapositive résolue) ; vide sans fond épinglé.
    Q_PROPERTY(QVariantMap pinnedBackground READ pinnedBackground NOTIFY changed)
    Q_PROPERTY(QString pinnedBackgroundName READ pinnedBackgroundName NOTIFY changed)
    // La bande défilante : { shown, messages, speed, position, size, color, background, backgroundOpacity }.
    Q_PROPERTY(QVariantMap ticker READ tickerMap NOTIFY changed)
    // Régie à deux pistes : LIVE (la scène à l'antenne) et PREVIEW (l'antenne plus les changements préparés ; sans
    // préparation, la diapositive suivante). Transition des envois de la régie : « slide » (celle de la diapositive),
    // « cut » ou « fade ».
    // Bandeau à l'antenne : la diapositive résolue en bandeau (vide s'il est retiré), dessinée par-dessus la base.
    Q_PROPERTY(QVariantMap bandSlide READ bandSlide NOTIFY changed)
    Q_PROPERTY(QString bandLabel READ bandLabel NOTIFY changed)
    // Le dernier bandeau montré (à l'antenne ou non) : ce que la Piste 2 rallume.
    Q_PROPERTY(QString bandSourceLabel READ bandSourceLabel NOTIFY changed)
    // Incrustation (PiP) à l'antenne : { id, mediaId, kind, source, name, x, y, w, h } (vide si retirée) ; le nom du
    // dernier média incrusté, à l'antenne ou non.
    Q_PROPERTY(QVariantMap pip READ pipMap NOTIFY changed)
    Q_PROPERTY(QString pipSourceLabel READ pipSourceLabel NOTIFY changed)
    Q_PROPERTY(bool pipAudio READ pipAudio NOTIFY changed)
    Q_PROPERTY(double pipVolume READ pipVolume NOTIFY changed)
    // Pourquoi le son de l'incrustation ne part pas, s'il est activé (répétition, déjà joué en base) ; vide sinon.
    Q_PROPERTY(QString pipAudioHold READ pipAudioHold NOTIFY changed)
    // Caméra en base (Piste 1) : { id, kind: "camera", source, name, x: 0, y: 0, w: 1, h: 1 }, vide sinon (ou effacée).
    Q_PROPERTY(QVariantMap cameraBase READ cameraBaseMap NOTIFY changed)
    Q_PROPERTY(QVariantMap liveScene READ liveSceneMap NOTIFY changed)
    Q_PROPERTY(QVariantMap previewScene READ previewSceneMap NOTIFY changed)
    Q_PROPERTY(bool previewPrepared READ isPreviewPrepared NOTIFY changed)
    Q_PROPERTY(QString takeTransition READ takeTransition WRITE setTakeTransition NOTIFY changed)
    Q_PROPERTY(bool safety READ isSafety NOTIFY changed)
    Q_PROPERTY(bool textCleared READ isTextCleared NOTIFY changed)
    Q_PROPERTY(bool mediaCleared READ isMediaCleared NOTIFY changed)
    // Calque des annonces : les annonces du service, l'une après l'autre en boucle, par-dessus le programme.
    Q_PROPERTY(bool announcementsOn READ isAnnouncementsOn NOTIFY changed)
    Q_PROPERTY(QVariantMap announcementSlide READ announcementSlide NOTIFY changed)
    Q_PROPERTY(QString announcementLabel READ announcementLabel NOTIFY changed)
    Q_PROPERTY(int announcementCount READ announcementCount NOTIFY changed)

    Q_PROPERTY(int selectedItem READ selectedItem NOTIFY changed)
    Q_PROPERTY(int selectedSlide READ selectedSlide NOTIFY changed)
    Q_PROPERTY(QString selectedItemTitle READ selectedItemTitle NOTIFY changed)
    Q_PROPERTY(QString selectedItemKind READ selectedItemKind NOTIFY changed)
    Q_PROPERTY(bool resumeAvailable READ isResumeAvailable NOTIFY changed)
    Q_PROPERTY(QString resumeLabel READ resumeLabel NOTIFY changed)

    Q_PROPERTY(lyne::VariantListModel *rundown READ rundown CONSTANT)
    Q_PROPERTY(lyne::VariantListModel *slides READ slides CONSTANT)

public:
    LiveSession(ServiceDocument *document, Library *library, QObject *parent = nullptr);

    // Lecteur du direct, facultatif (absent dans les tests sans multimédia).
    void setMediaEngine(MediaEngine *engine);
    // Le lecteur des séquences au programme : une séquence envoyée part du début ; une retouche appliquée garde
    // l'instant ; sa règle de fin « next » fait passer à l'élément suivant, et seulement elle.
    void setSequencePlayer(SequencePlayer *player);

    int revision() const { return m_revision; }
    bool isServiceOpen() const;
    QString serviceName() const;
    QString serviceStatus() const;
    QString serviceStatusText() const;

    int liveItem() const;
    int liveSlide() const;
    bool isOnAir() const { return !m_programSlideId.isEmpty(); }
    bool hasNext() const;
    bool hasPrevious() const;
    QString liveItemTitle() const;
    QString liveSlideLabel() const;
    QString nextLabel() const;
    QString currentNotes() const;

    QVariantMap programSlide() const { return m_programResolved; }
    QVariantMap currentSlide() const;
    QVariantMap nextSlide() const;
    QVariantMap safetySlide() const;
    qint64 programSince() const { return m_programSince; }
    QStringList programWarnings() const;
    bool isProgramPending() const { return m_programPending; }
    bool isMediaEnded() const { return m_mediaEnded; }
    QString mediaEndAction() const { return m_mediaEndAction; }

    bool isRehearsal() const { return m_rehearsal; }
    bool isBlack() const { return m_mix.black; }
    bool isSafety() const { return m_mix.safety; }
    bool isTextCleared() const { return m_mix.content.cleared; }
    bool isMediaCleared() const { return m_mix.background.cleared; }

    int selectedItem() const;
    int selectedSlide() const;
    QString selectedItemTitle() const;
    QString selectedItemKind() const;
    bool isResumeAvailable() const;
    QString resumeLabel() const;

    VariantListModel *rundown() { return &m_rundownModel; }
    VariantListModel *slides() { return &m_slidesModel; }

    // --- Navigation : chaque commande renvoie false si elle n'a rien pu faire ---
    Q_INVOKABLE bool start();                       // première diapositive du déroulé
    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    Q_INVOKABLE bool goTo(int item, int slide);
    Q_INVOKABLE bool goToItem(int item);            // première diapositive de l'élément
    // Diapositives d'un élément qui n'est pas (encore) au déroulé, mises en forme comme elles le
    // seraient à l'antenne avec le thème du service : pour prévisualiser avant d'ajouter.
    QVariantList previewSlides(const ServiceItem &item) const;
    Q_INVOKABLE bool sendSelectionLive();           // « Envoyer en direct »
    Q_INVOKABLE bool resume();                      // reprendre là où le direct s'est arrêté
    // Envoie à l'antenne les retouches faites sur la diapositive au programme, sans la relancer : le
    // compte à rebours continue, la vidéo ne repart pas du début si son média n'a pas changé.
    Q_INVOKABLE bool applyProgramEdits();
    Q_INVOKABLE void dismissResume();

    // --- Sécurités d'affichage -------------------------------------------------------
    Q_INVOKABLE void setBlack(bool on);
    Q_INVOKABLE void toggleBlack();
    Q_INVOKABLE void setSafety(bool on);
    Q_INVOKABLE void toggleSafety();
    Q_INVOKABLE void setTextCleared(bool on);
    Q_INVOKABLE void setMediaCleared(bool on);
    Q_INVOKABLE void clearAll();
    // Affiche ou efface un canal : background, content, announcements, safety, black. Faux si le nom est inconnu
    // ou si rien ne peut s'afficher (annonces sans annonce au déroulé).
    Q_INVOKABLE bool setChannelShown(const QString &channel, bool shown);
    QVariantMap mixMap() const;
    // Épingle une vidéo ou une image de la bibliothèque en fond du programme : elle reste en place (et continue
    // de jouer) quand les diapositives changent ; seul leur texte change par-dessus. Faux, avec le motif au journal,
    // si le média n'existe pas, n'est pas une vidéo ou une image, ou si son fichier manque.
    Q_INVOKABLE bool pinBackground(const QString &mediaId);
    Q_INVOKABLE void unpinBackground();
    // Bande défilante. L'afficher la fait partir de la droite ; elle ne dépend pas des diapositives. Faux sans message.
    Q_INVOKABLE bool setTickerShown(bool shown);
    // Une ligne par message. En cours de défilement, la nouvelle liste part à la fin du passage en cours.
    Q_INVOKABLE void setTickerMessages(const QString &text);
    // speed (px/s, 20 à 800 ; changée en cours, la position reste continue), position (bottom, top), size (16 à 160),
    // color, background (#rrggbb), backgroundOpacity (0 à 1). Faux si la valeur ou le réglage est inconnu.
    Q_INVOKABLE bool setTickerOption(const QString &key, const QVariant &value);
    // Les messages à l'écran à l'instant `nowMs` de l'horloge commune : [{ seq, text, x, width }], x en pixels de la
    // scène (1920). Appelé à chaque image par chaque sortie : toutes dessinent la même chose.
    Q_INVOKABLE QVariantList tickerLayout(double nowMs) const;
    QVariantMap tickerMap() const;

    QVariantMap bandSlide() const;
    QString bandLabel() const;
    QString bandSourceLabel() const;
    // Position du bandeau dans le déroulé ({-1, -1} s'il est retiré ou si sa diapositive a disparu).
    int bandItem() const;
    int bandSlideIndex() const;
    // Montre une diapositive du déroulé en bandeau (refusé pour une section ou une diapositive absente) ; la base,
    // le déroulé et la position ne bougent pas.
    Q_INVOKABLE bool showBand(int item, int slide);
    QVariantMap pipMap() const;
    QString pipSourceLabel() const;
    // Incruste une image ou une vidéo de la bibliothèque (refusé : média absent, son seul, fichier introuvable) ; la
    // base et le texte ne bougent pas. Le cadre est une fraction de l'image, ramenée dedans.
    Q_INVOKABLE bool showPip(const QString &mediaId);
    Q_INVOKABLE void hidePip();
    Q_INVOKABLE bool setPipRect(double x, double y, double w, double h);
    Q_INVOKABLE void setPipAudio(bool on);
    Q_INVOKABLE void setPipVolume(double volume);
    bool pipAudio() const { return m_mix.pip.audio; }
    double pipVolume() const { return m_mix.pip.volume; }
    QString pipAudioHold() const;
    // La source dont le son part à l'antenne (vidéo incrustée, à l'antenne, son activé) ; vide : aucune.
    QUrl pipAudibleSource() const;
    // Les médias incrustables : { id, name, kind }, images et vidéos présentes.
    Q_INVOKABLE QVariantList pipChoices() const;

    // Caméras : l'annuaire du poste (ou un annuaire simulé, dans les essais). Sans annuaire, toute caméra est refusée.
    void setCameraDirectory(const CameraDirectory *directory) { m_cameras = directory; }
    QVariantMap cameraBaseMap() const;
    // La caméra remplace la diapositive en base : texte de la diapositive masqué, son média arrêté ; bandeau, titres,
    // bande défilante et annonces restent par-dessus. Une diapositive envoyée ensuite la remplace.
    Q_INVOKABLE bool showCameraBase(const QString &cameraId);
    // Incruste une caméra (au lieu d'un média).
    Q_INVOKABLE bool showPipCamera(const QString &cameraId);
    Q_INVOKABLE void hideBand();

    Scene liveScene() const;
    Scene previewScene() const;
    QVariantMap liveSceneMap() const;
    QVariantMap previewSceneMap() const;
    // Une scène en mots (U2), pour les moniteurs et la barre d'état : sa base et ses superpositions allumées.
    struct SceneWords {
        QString base;           // « Caméra « Ogah » », « Diapo « Chant — Couplet 1 » », « Vidéo « x » » ; vide : rien
        QString kind;           // none | slide | video | image | camera | cleared (base effacée)
        QString cameraSource;   // base caméra : sa source dans le pool (pour savoir si des images arrivent)
        QStringList overlays;   // « Bandeau », « PiP « x » », « Bande défilante », « Annonces », « Titre », « Logo »
    };
    SceneWords describe(const Scene &scene) const;
    bool isPreviewPrepared() const { return !m_prepared.isEmpty(); }
    QString takeTransition() const { return m_takeTransition; }
    void setTakeTransition(const QString &transition);
    // Gestes de la régie. Une référence désigne la Piste 1 ({"track":"base","item":i,"slide":s}, ou "itemId") ou la
    // Piste 2 ({"track":"overlay","id","kind","on","params"}, ou seulement "id" et "on" pour une superposition connue).
    // Un refus est écrit au journal, en clair, et rien ne bouge.
    Q_INVOKABLE bool sendToPreview(const QVariantMap &ref);       // prépare ; l'antenne ne bouge pas
    Q_INVOKABLE bool sendDirectToLive(const QVariantMap &ref);    // à l'antenne tout de suite ; PREVIEW ne bouge pas
    Q_INVOKABLE bool takePreviewToLive();                         // l'antenne devient PREVIEW ; la préparation repart à zéro
    Q_INVOKABLE void clearPreview();                              // oublie la préparation : PREVIEW montre la suivante
    // « text », « media », « base » (texte et fond), l'identifiant d'une superposition, « all ».
    Q_INVOKABLE bool clearLayer(const QString &layer);
    QVariantMap pinnedBackground() const;
    QString pinnedBackgroundName() const;
    const ProgramMix &mix() const { return m_mix; }
    void setRehearsal(bool on);

    // --- Calque des annonces ------------------------------------------------------------
    // Les diapositives des éléments « annonce » visibles du déroulé passent l'une après l'autre, en boucle,
    // par-dessus le programme, sans le changer ni déplacer le pointeur ; Noir et Sécurité restent au-dessus.
    // Chacune reste la durée de son élément (entre 3 et 120 s), sinon kAnnouncementSeconds.
    // « Effacer annonces » (ou « Effacer tout ») rend le programme tel qu'il était.
    static constexpr int kAnnouncementSeconds = 8;
    bool isAnnouncementsOn() const { return m_mix.overlay.announcements; }
    QVariantMap announcementSlide() const;
    QString announcementLabel() const;
    int announcementCount() const { return int(announcementSequence().size()); }
    // Lance la boucle, ou passe à l'annonce suivante si elle tourne déjà. Faux s'il n'y a aucune annonce.
    Q_INVOKABLE bool startAnnouncements();
    Q_INVOKABLE void nextAnnouncement();
    Q_INVOKABLE void clearAnnouncements();

    // --- Sélection ----------------------------------------------------------------------
    Q_INVOKABLE void selectItem(int item);
    Q_INVOKABLE void selectSlide(int item, int slide);

    // Diapositive prête à dessiner (vignettes, inspecteur).
    Q_INVOKABLE QVariantMap resolvedSlide(int item, int slide) const;

    // Photographie de l'état, diffusée aux télécommandes jumelées.
    QJsonObject snapshot() const;

    // Le style du thème d'un élément : le sien, sinon celui du service, sinon celui par défaut.
    QJsonObject themeStyleFor(const ServiceItem &item) const;
    // Les éléments du déroulé ouvert.
    const QList<ServiceItem> &serviceItems() const { return service().items; }

signals:
    void changed();

private:
    struct Position {
        int item = -1;
        int slide = -1;
        bool isValid() const { return item >= 0 && slide >= 0; }
        bool operator==(const Position &) const = default;
    };

    const Service &service() const;
    QList<Position> sequence() const;   // diapositives des éléments visibles, dans l'ordre
    Position pointer() const;           // position du pointeur dans le déroulé courant
    Position positionOf(const QString &itemId, const QString &slideId) const;
    Position nextPosition() const;
    Position upcomingPosition() const;         // ce que montre PREVIEW : la base préparée, sinon la suivante
    Position positionOfBase(const SceneBase &base) const;
    // forPreview : une superposition nommée seulement par son identifiant est reprise telle que PREVIEW la montre
    // (préparation comprise) ; sinon telle qu'elle est à l'antenne.
    std::optional<SceneChanges> changesFromRef(const QVariantMap &ref, QString *why, bool forPreview) const;
    bool applyToLive(const Scene &target);
    void applyTickerOverlay(const SceneOverlay &overlay);
    QVariantMap sceneMap(const Scene &scene) const;
    QVariantMap pipDescription(const QString &mediaId, const QJsonObject &rect) const;
    QString pipRefusal(const QString &mediaId) const;
    QString cameraRefusal(const QString &cameraId) const;
    QString cameraName(const QString &cameraId) const;
    QVariantMap cameraDescription(const QString &cameraId, double x, double y, double w, double h, const QString &prefix) const;
    bool cameraPrepared() const { return m_prepared.base && m_prepared.base->kind == SceneBase::Kind::Camera; }
    Position previousPosition() const;
    bool movePointer(const Position &position);
    void applyProgram(const Position &position);
    void refreshAfterDocumentChange();
    void rebuildModels();
    void updateMedia();
    void updateSequence();
    void onSequenceFinished();
    void persistSession();
    QList<Position> announcementSequence() const;
    void showAnnouncement(const Position &position);
    void followAnnouncements();
    QVariantMap resolveAt(const Position &position) const;
    MediaAsset lookupMedia(const QString &mediaId) const;
    void notify();

    ServiceDocument *m_document = nullptr;
    Library *m_library = nullptr;
    MediaEngine *m_media = nullptr;
    VariantListModel m_rundownModel;
    VariantListModel m_slidesModel;

    // Repères mémorisés par identifiants : ils survivent aux réorganisations du déroulé.
    QString m_pointerItemId;
    QString m_pointerSlideId;
    QString m_programItemId;
    QString m_programSlideId;
    QString m_selectedItemId;
    QString m_selectedSlideId;
    QString m_resumeItemId;
    QString m_resumeSlideId;

    // Dernière position connue du pointeur, en index. Si la diapositive à
    // l'antenne est supprimée du déroulé, « Suivant » repart de cet endroit
    // au lieu de revenir au début.
    Position m_lastPointer;

    QVariantMap m_programResolved;   // conservé même si la diapositive est supprimée du déroulé
    QString m_loadedMediaId;
    qint64 m_programSince = 0;
    int m_revision = 0;
    // PREVIEW et LIVE décrits une fois par changement d'état : l'interface les lit à de nombreux endroits, et décrire
    // PREVIEW résout une diapositive (mise en page du texte).
    mutable QVariantMap m_previewSceneCache;
    mutable QVariantMap m_liveSceneCache;
    mutable int m_previewSceneRevision = -1;
    mutable int m_liveSceneRevision = -1;
    bool m_rehearsal = false;
    bool m_programPending = false;
    bool m_mediaEnded = false;
    QString m_mediaEndAction;
    void onMediaFinished();
    // Le programme en canaux (fond, contenu, annonces, sécurité, noir) : chacun s'affiche et s'efface seul.
    ProgramMix m_mix;
    ProgramMix m_resumeMix;            // état des canaux à rendre avec la reprise
    const CameraDirectory *m_cameras = nullptr;
    SceneChanges m_prepared;           // préparation de PREVIEW (non enregistrée : une reprise rend LIVE seulement)
    QString m_takeTransition = QStringLiteral("slide");
    QString m_transitionOverride;      // transition imposée au prochain envoi au programme par la régie
    double tickerDistance(qint64 nowMs) const;
    QList<double> tickerWidths(const QStringList &messages) const;
    mutable QHash<QString, double> m_tickerWidths;   // largeur mesurée d'un message, par taille
    bool m_autoplayPending = false;

    SequencePlayer *m_sequence = nullptr;
    QVariantMap m_sequenceResolved;
    qint64 m_sequenceSince = 0;

    QString m_announcementItemId;
    QString m_announcementSlideId;
    QVariantMap m_announcementResolved;
    QTimer m_announcementTimer;
};

} // namespace lyne
