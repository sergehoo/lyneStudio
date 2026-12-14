#pragma once

#include "content/Bible.h"
#include "content/SlideBuilder.h"
#include "core/VariantListModel.h"
#include "media/MediaImporter.h"

#include <QObject>
#include <QUrl>
#include <QVariantMap>

namespace lyne {

class Library;
class LiveSession;
class ServiceDocument;

// Façade entre l'interface QML et le moteur : listes de la bibliothèque,
// opérations sur le service ouvert, le déroulé, les diapositives, les
// chants, la Bible, les médias et les thèmes. Elle ne contient pas de règle
// métier : elle appelle Library, ServiceDocument et LiveSession, et rapporte
// à l'opérateur ce qui a réussi ou échoué.
class StudioController : public QObject
{
    Q_OBJECT
    Q_PROPERTY(lyne::VariantListModel *services READ services CONSTANT)
    Q_PROPERTY(lyne::VariantListModel *songs READ songs CONSTANT)
    Q_PROPERTY(lyne::VariantListModel *media READ media CONSTANT)
    Q_PROPERTY(lyne::VariantListModel *themes READ themes CONSTANT)
    Q_PROPERTY(lyne::VariantListModel *translations READ translations CONSTANT)
    Q_PROPERTY(lyne::MediaImporter *importer READ importer CONSTANT)

    Q_PROPERTY(QString songSearch READ songSearch WRITE setSongSearch NOTIFY searchChanged)
    Q_PROPERTY(QString mediaSearch READ mediaSearch WRITE setMediaSearch NOTIFY searchChanged)
    // Médias : dossier montré (vide : tous), dossiers utilisés ; listes de lecture.
    Q_PROPERTY(QString mediaFolder READ mediaFolder WRITE setMediaFolder NOTIFY searchChanged)
    Q_PROPERTY(QStringList mediaFolders READ mediaFolders NOTIFY mediaFoldersChanged)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)

    Q_PROPERTY(QString currentServiceId READ currentServiceId NOTIFY documentChanged)
    Q_PROPERTY(QString serviceThemeId READ serviceThemeId NOTIFY documentChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY documentChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY documentChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY documentChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY documentChanged)
    Q_PROPERTY(QString libraryPath READ libraryPath CONSTANT)

public:
    StudioController(Library *library, ServiceDocument *document, LiveSession *live, QObject *parent = nullptr);

    VariantListModel *services() { return &m_services; }
    VariantListModel *songs() { return &m_songs; }
    VariantListModel *media() { return &m_media; }
    VariantListModel *themes() { return &m_themes; }
    VariantListModel *translations() { return &m_translations; }
    MediaImporter *importer() { return &m_importer; }

    QString songSearch() const { return m_songSearch; }
    QString mediaSearch() const { return m_mediaSearch; }
    void setSongSearch(const QString &text);
    void setMediaSearch(const QString &text);
    QString mediaFolder() const { return m_mediaFolder; }
    void setMediaFolder(const QString &folder);
    QStringList mediaFolders() const { return m_mediaFolders; }
    QVariantList playlists() const { return m_playlists; }

    QString currentServiceId() const;
    QString serviceThemeId() const;
    bool canUndo() const;
    bool canRedo() const;
    QString undoText() const;
    QString redoText() const;
    QString libraryPath() const;

    // Rouvre le dernier service utilisé (reprise après fermeture, voulue ou non).
    void reopenLastService();

    // --- Services -------------------------------------------------------------
    Q_INVOKABLE bool newService(const QString &name);
    Q_INVOKABLE bool openService(const QString &serviceId);
    Q_INVOKABLE bool saveServiceAs(const QString &name);
    Q_INVOKABLE bool renameService(const QString &name);
    Q_INVOKABLE bool deleteService(const QString &serviceId);
    Q_INVOKABLE bool setServiceTheme(const QString &themeId);
    Q_INVOKABLE bool setServiceStatus(const QString &status);

    // Paquet .lyne-show : export du service ouvert, import dans la bibliothèque.
    // Renvoient { ok, message } ; le détail est aussi journalisé.
    Q_INVOKABLE QVariantMap exportService(const QUrl &target);
    Q_INVOKABLE QVariantMap importShow(const QUrl &source);

    // Copie cohérente de la base locale (services, chants, Bible, thèmes,
    // réglages) dans un fichier choisi. Les fichiers médias n'y sont pas.
    Q_INVOKABLE QVariantMap backupLibrary(const QUrl &target);

    // --- Déroulé : les ajouts se placent après l'élément sélectionné ---------------
    Q_INVOKABLE int addSong(const QString &songId);
    Q_INVOKABLE int addScripture(const QString &translationId, const QString &referenceText);
    // --- Titres animés : modèles de Lyne -----------------------------------------------------
    // { templateId, name, category, categoryLabel, description, fields: [{ key, label, sample, multiline }] }
    Q_INVOKABLE QVariantList titleTemplates() const;
    // La diapositive du modèle, mise en forme avec le thème du service ; un champ vide montre son exemple.
    Q_INVOKABLE QVariantMap titlePreview(const QString &templateId, const QVariantMap &values) const;
    Q_INVOKABLE int addTitle(const QString &templateId, const QVariantMap &values);
    // Entrées et sorties que le rendu sait jouer : [{ key, label }].
    Q_INVOKABLE QVariantList motionChoices(bool out) const;

    // Ajoute au déroulé, après l'élément sélectionné, un élément déjà fabriqué, et le sélectionne.
    int addBuiltItem(const ServiceItem &item) { return addItemAndSelect(item); }

    // --- Passages bibliques -------------------------------------------------------------------
    // Un passage mis en page pour son thème (celui des options, sinon celui du service) : chaque diapositive
    // tient à la taille du texte du thème, sans réduction au rendu. L'élément garde traduction, référence,
    // options et provenance, et l'empreinte de ses diapositives pour savoir si on les a retouchées.
    ServiceItem buildScripture(const BibleTranslation &translation, const BiblePassage &passage,
                               const QList<BibleVerse> &verses, const SlideBuilder::Options &options) const;
    // Remet en page un passage du déroulé pour son thème actuel, à partir de sa référence et de ses options.
    // Refusé (faux, avec le motif) si ses diapositives ont été retouchées à la main ou si la traduction manque.
    bool reflowScripture(ServiceItem *item, QString *error = nullptr) const;
    // « Remettre en page » depuis l'inspecteur : une seule étape à annuler.
    Q_INVOKABLE bool reflowItem(int index);
    // --- Séquences de montage ------------------------------------------------------------------
    // Nouvelle séquence (pistes Vidéo, Images, Textes, Titres, Son), après l'élément sélectionné.
    Q_INVOKABLE int addSequence(const QString &title);
    // Le montage d'un élément pour l'éditeur : tracks, markers, loop, endAction, duration, et media (nom, genre,
    // durée, absent) pour chaque média employé.
    Q_INVOKABLE QVariantMap sequenceOf(int item) const;
    // Une opération de montage (addTrack, removeTrack, moveTrack, setTrack, renameTrack, addMedia, addText,
    // addTextsFromItem, moveClip, trimClip, splitClip, duplicateClip, removeClip, setClip, setKeyframe,
    // removeKeyframe, addMarker, removeMarker, setSequence), en une étape à annuler. { ok, message, id }
    Q_INVOKABLE QVariantMap editSequence(int item, const QString &operation, const QVariantMap &arguments);
    // L'instant aimanté le plus proche (bords des clips, repères, curseur, début).
    Q_INVOKABLE qint64 snapSequenceTime(int item, qint64 t, qint64 threshold, qint64 playhead, const QString &ignoreClip) const;

    // Remplace un élément du déroulé, en une étape à annuler (reprise d'un passage dans l'espace Bible).
    bool replaceItem(int index, const ServiceItem &item, const QString &description);
    QString lastDocumentError() const;
    Q_INVOKABLE int addAnnouncement(const QString &title, const QString &body);
    Q_INVOKABLE int addMedia(const QString &mediaId);
    Q_INVOKABLE int addCountdown(int seconds, const QString &caption);
    Q_INVOKABLE int addSection(const QString &title);
    Q_INVOKABLE int addFreeItem(const QString &title);
    Q_INVOKABLE bool removeItem(int index);
    Q_INVOKABLE int duplicateItem(int index);
    Q_INVOKABLE bool moveItem(int from, int to);
    Q_INVOKABLE bool setItemHidden(int index, bool hidden);
    Q_INVOKABLE bool setItemField(int index, const QString &field, const QVariant &value);
    Q_INVOKABLE QVariantMap itemInfo(int index) const;

    // --- Diapositives ---------------------------------------------------------------
    Q_INVOKABLE int addSlide(int item);
    Q_INVOKABLE bool removeSlide(int item, int slide);
    Q_INVOKABLE int duplicateSlide(int item, int slide);
    Q_INVOKABLE bool moveSlide(int item, int from, int to);
    Q_INVOKABLE bool setSlideField(int item, int slide, const QString &field, const QVariant &value);
    Q_INVOKABLE QVariantMap slideInfo(int item, int slide) const;

    // Objets d'une diapositive. Une valeur absente (undefined) rend le réglage au thème.
    Q_INVOKABLE QString addObject(int item, int slide, const QString &type, const QString &mediaId = {});
    Q_INVOKABLE bool removeObject(int item, int slide, const QString &objectId);
    // Copie de l'objet, légèrement décalée, juste devant lui. Renvoie l'identifiant de la copie.
    Q_INVOKABLE QString duplicateObject(int item, int slide, const QString &objectId);
    // La diapositive lit-elle déjà un média (fond vidéo ou son, objet vidéo) ? Le direct n'en lit qu'un.
    Q_INVOKABLE bool slideHasPlayableMedia(int item, int slide) const;
    Q_INVOKABLE bool updateObject(int item, int slide, const QString &objectId, const QVariantMap &changes);
    Q_INVOKABLE bool reorderObject(int item, int slide, const QString &objectId, int delta);
    // Fond propre à une diapositive : { type: "theme" } | { type: "color", color } | { type: "gradient", from, to, direction }
    // | { type: "media", mediaId, fit, opacity, loop } ; « dim » assombrit tout fond propre.
    Q_INVOKABLE bool setSlideBackground(int item, int slide, const QVariantMap &background);
    // Change un seul réglage du fond en place (couleur, cadrage, opacité, assombrissement, boucle…).
    Q_INVOKABLE bool setBackgroundOption(int item, int slide, const QString &key, const QVariant &value);

    // --- Chants ------------------------------------------------------------------------
    Q_INVOKABLE QVariantMap songDetails(const QString &songId) const;
    Q_INVOKABLE QVariantMap saveSong(const QString &songId, const QString &text, const QString &rightsStatus);
    Q_INVOKABLE bool deleteSong(const QString &songId);

    // --- Bible ---------------------------------------------------------------------------
    Q_INVOKABLE QVariantMap importBible(const QUrl &file);
    Q_INVOKABLE QVariantMap lookupScripture(const QString &translationId, const QString &referenceText) const;
    Q_INVOKABLE QVariantList searchScripture(const QString &translationId, const QString &text) const;
    Q_INVOKABLE bool deleteTranslation(const QString &translationId);

    // --- Médias -----------------------------------------------------------------------------
    Q_INVOKABLE QVariantMap mediaDetails(const QString &mediaId) const;
    Q_INVOKABLE bool deleteMedia(const QString &mediaId);
    // Range un média dans un dossier (vide : aucun dossier).
    Q_INVOKABLE bool setMediaFolderOf(const QString &mediaId, const QString &folder);

    // Listes de lecture : des médias dans un ordre, envoyés au déroulé d'un geste et enchaînés.
    Q_INVOKABLE QString createPlaylist(const QString &name);
    Q_INVOKABLE bool renamePlaylist(const QString &playlistId, const QString &name);
    Q_INVOKABLE bool deletePlaylist(const QString &playlistId);
    Q_INVOKABLE bool addToPlaylist(const QString &playlistId, const QString &mediaId);
    Q_INVOKABLE bool removeFromPlaylist(const QString &playlistId, int index);
    Q_INVOKABLE bool movePlaylistEntry(const QString &playlistId, int index, int delta);
    // Ajoute la liste au déroulé : une section à son nom, puis un élément par média. Chacun passe au suivant
    // à sa fin, le dernier finit au noir. Une seule étape à annuler. Renvoie l'index de la section.
    Q_INVOKABLE int addPlaylistToRundown(const QString &playlistId);

    // --- Thèmes ------------------------------------------------------------------------------
    Q_INVOKABLE QString duplicateTheme(const QString &themeId, const QString &name);
    Q_INVOKABLE bool deleteTheme(const QString &themeId);
    Q_INVOKABLE bool setThemeValue(const QString &themeId, const QString &path, const QVariant &value);
    Q_INVOKABLE QVariantMap themeDetails(const QString &themeId) const;
    // Image de fond d'un thème personnel : un calque « fond » sur toute la scène, posé sur la couleur ou le dégradé
    // du thème (visible sous une image ajustée ou transparente). mediaId vide : l'image est retirée.
    Q_INVOKABLE bool setThemeBackgroundImage(const QString &themeId, const QString &mediaId);
    // « fit » (cover, contain, stretch) ou « opacity » (0,05 à 1).
    Q_INVOKABLE bool setThemeBackgroundImageOption(const QString &themeId, const QString &key, const QVariant &value);
    // Les images de la bibliothèque, pour le choix : [{ mediaId, name, missing }].
    Q_INVOKABLE QVariantList imageChoices() const;

    // Cadres d'un thème personnel (calques « shape »), dans l'ordre d'empilement : le premier est le plus bas,
    // toujours au-dessus de l'image de fond. Ajout : un bandeau en bas de l'écran ; renvoie son identifiant.
    Q_INVOKABLE QString addThemeShape(const QString &themeId);
    // x, y, w, h (fractions de l'écran), color, opacity, radius (px), borderColor, borderWidth (px),
    // overText (au-dessus du texte), layout (« » : toutes les mises en page, sinon une seule).
    Q_INVOKABLE bool setThemeShapeValue(const QString &themeId, const QString &shapeId, const QString &key, const QVariant &value);
    // Un cran plus haut (+1) ou plus bas (−1) dans la pile ; jamais sous l'image de fond.
    Q_INVOKABLE bool moveThemeShape(const QString &themeId, const QString &shapeId, int direction);
    Q_INVOKABLE bool removeThemeShape(const QString &themeId, const QString &shapeId);
    // Les couleurs du thème d'un élément (textes, fond, bandeau…), sans doublon : la palette « du thème ».
    Q_INVOKABLE QVariantList themeColorsFor(int item) const;
    Q_INVOKABLE QVariantMap themePreview(const QString &themeId) const;

    // --- Annulation ----------------------------------------------------------------------------
    Q_INVOKABLE bool undo();
    Q_INVOKABLE bool redo();

    Q_INVOKABLE static QVariantList rightsChoices();
    // Fonds fournis par Lyne (galerie de l'onglet Médias) : { id, name, category, light, installed }.
    Q_INVOKABLE QVariantList backgroundTemplateList() const;
    // Dessine le fond en 1920 x 1080 et l'ajoute à la bibliothèque par l'import habituel (copie gérée par Lyne,
    // droits « appartient à l'organisation »). Le résultat arrive par importer.finished. Faux s'il est inconnu,
    // déjà présent ou si un import est en cours.
    Q_INVOKABLE QVariantMap installBackground(const QString &id);
    Q_INVOKABLE static QString pathFromUrl(const QUrl &url);
    // Lit un fichier texte (UTF-8, 1 Mo au plus) pour l'import de paroles.
    // Renvoie { ok, text, error }.
    Q_INVOKABLE QVariantMap readTextFile(const QUrl &file) const;

signals:
    // level : "info", "warning" ou "error". Affiché à l'opérateur et journalisé.
    void notice(const QString &level, const QString &text);
    void documentChanged();
    void searchChanged();
    void mediaFoldersChanged();
    void playlistsChanged();

private:
    void refreshServices();
    void refreshSongs();
    void refreshMedia();
    void refreshThemes();
    void refreshTranslations();
    int insertPosition() const;
    int addItemAndSelect(const ServiceItem &item);
    bool report(bool ok, const QString &failure);
    void warn(const QString &text);
    bool validSlide(int item, int slide) const;
    QJsonArray objectsOf(int item, int slide) const;
    bool storeObjects(int item, int slide, const QJsonArray &objects, const QString &description);

    Library *m_library = nullptr;
    ServiceDocument *m_document = nullptr;
    LiveSession *m_live = nullptr;
    VariantListModel m_services;
    VariantListModel m_songs;
    VariantListModel m_media;
    QString m_mediaFolder;
    QStringList m_mediaFolders;
    QVariantList m_playlists;
    void refreshPlaylists();
    VariantListModel m_themes;
    VariantListModel m_translations;
    MediaImporter m_importer;
    QString m_songSearch;
    QString m_mediaSearch;
};

} // namespace lyne
