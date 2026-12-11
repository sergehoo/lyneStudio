#pragma once

#include "data/Database.h"
#include "data/Model.h"

#include <QObject>

namespace lyne {

// Bibliothèque locale : thèmes, médias, chants, traductions bibliques
// importées, services et réglages. Chaque écriture est validée aussitôt dans
// SQLite : il n'y a pas d'état « non enregistré » à perdre en cas d'arrêt
// brutal.
class Library : public QObject
{
    Q_OBJECT

public:
    explicit Library(QObject *parent = nullptr);
    ~Library() override;

    // Ouvre la bibliothèque rangée dans `directory` (créé au besoin) :
    // base `lyne-studio.sqlite` et dossier `medias` pour les copies gérées.
    bool open(const QString &directory);
    void close();
    bool isOpen() const { return m_database.isOpen(); }

    QString lastError() const { return m_lastError; }
    QString directory() const { return m_directory; }
    QString mediaDirectory() const;
    Database &database() { return m_database; }

    // --- Réglages -----------------------------------------------------------
    QString setting(const QString &key, const QString &fallback = {}) const;
    bool setSetting(const QString &key, const QString &value);
    QJsonObject settingObject(const QString &key) const;
    bool setSettingObject(const QString &key, const QJsonObject &value);

    // --- Thèmes -------------------------------------------------------------
    QList<Theme> themes() const;
    Theme theme(const QString &id) const;          // id vide si introuvable
    bool saveTheme(Theme &theme);                  // attribue un id au besoin
    bool deleteTheme(const QString &id);           // les thèmes fournis ne se suppriment pas
    QString defaultThemeId() const;

    // --- Médias -------------------------------------------------------------
    QList<MediaAsset> media(const QString &search = {}) const;
    MediaAsset mediaAsset(const QString &id) const;
    bool saveMedia(MediaAsset &asset);
    bool deleteMedia(const QString &id);           // retire la fiche ; le fichier d'origine n'est jamais supprimé
    // Dossier de rangement d'un média (n'est jamais écrasé par une mise à jour de la fiche) ; dossiers utilisés.
    bool setMediaFolder(const QString &id, const QString &folder);
    QStringList mediaFolders() const;

    // Listes de lecture.
    QList<Playlist> playlists() const;
    Playlist playlist(const QString &id) const;
    bool savePlaylist(Playlist &playlist);
    bool deletePlaylist(const QString &id);

    // --- Chants -------------------------------------------------------------
    QList<Song> songs(const QString &search = {}) const;
    Song song(const QString &id) const;
    bool saveSong(Song &song);
    bool deleteSong(const QString &id);

    // --- Bible --------------------------------------------------------------
    QList<BibleTranslation> translations() const;
    BibleTranslation translation(const QString &id) const;
    // Remplace entièrement une traduction de même identifiant.
    bool importTranslation(BibleTranslation &translation, const QList<BibleVerse> &verses);
    bool deleteTranslation(const QString &id);
    QList<BibleVerse> verses(const QString &translationId, int book, int chapter, int fromVerse, int toVerse) const;
    int verseCount(const QString &translationId, int book, int chapter) const;
    QList<BibleVerse> searchVerses(const QString &translationId, const QString &text, int limit = 50) const;
    // Versets de (chapterFrom, verseFrom) à (chapterTo, verseTo) compris, dans l'ordre ; verseFrom 0 :
    // depuis le début du chapitre ; verseTo 0 : jusqu'à sa fin.
    QList<BibleVerse> versesBetween(const QString &translationId, int book, int chapterFrom, int verseFrom, int chapterTo,
                                    int verseTo) const;
    // Nombre de versets de chaque chapitre du livre dans cette traduction (indice 0 : chapitre 1).
    QList<int> chapterVerseCounts(const QString &translationId, int book) const;

    // --- Services -----------------------------------------------------------
    QList<ServiceSummary> services() const;
    bool hasService(const QString &id) const;
    Service service(const QString &id) const;      // id vide si introuvable
    bool saveService(Service &service);            // met à jour dates et révision
    bool deleteService(const QString &id);

    // --- Repères de contenu : favori, mots-clés, langue, catégorie -----------------------------
    ContentMark mark(const QString &kind, const QString &id) const;
    QList<ContentMark> marks() const;
    // Un repère vide (ni favori, ni mot-clé, ni langue, ni catégorie) est retiré.
    bool saveMark(const ContentMark &mark);

    // --- Éléments gardés pour être réutilisés -------------------------------------------------------
    QList<SavedItem> savedItems() const;
    SavedItem savedItem(const QString &id) const;
    bool saveItem(SavedItem &saved);
    bool deleteSavedItem(const QString &id);

signals:
    void contentChanged();
    void themesChanged();
    void mediaChanged();
    void playlistsChanged();
    void songsChanged();
    void bibleChanged();
    void servicesChanged();

private:
    bool fail(const QString &context, const QString &detail) const;
    void ensureBuiltinThemes();

    Database m_database;
    QString m_directory;
    mutable QString m_lastError;
};

} // namespace lyne
