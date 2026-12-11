#include "data/Library.h"

#include "content/BuiltinThemes.h"
#include "core/TextUtils.h"

#include <QDir>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QVariant>

namespace lyne {

namespace {

QString toText(const QJsonObject &object)
{
    return QString::fromUtf8(QJsonDocument(object).toJson(QJsonDocument::Compact));
}

QString toText(const QJsonArray &array)
{
    return QString::fromUtf8(QJsonDocument(array).toJson(QJsonDocument::Compact));
}

QJsonObject toObject(const QVariant &value)
{
    return QJsonDocument::fromJson(value.toString().toUtf8()).object();
}

QJsonArray toArray(const QVariant &value)
{
    return QJsonDocument::fromJson(value.toString().toUtf8()).array();
}

// Qt SQL lie une QString nulle comme NULL ; les colonnes texte de la base
// sont NOT NULL, donc on lie toujours une chaîne, fût-elle vide.
QString text(const QString &value)
{
    return value.isNull() ? QString(QLatin1String("")) : value;
}

QString nowText()
{
    return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
}

QDateTime toDateTime(const QVariant &value)
{
    return QDateTime::fromString(value.toString(), Qt::ISODateWithMs).toLocalTime();
}

Song songFromQuery(const QSqlQuery &query)
{
    Song song;
    song.id = query.value(0).toString();
    song.title = query.value(1).toString();
    song.author = query.value(2).toString();
    song.copyright = query.value(3).toString();
    const QJsonArray sections = toArray(query.value(4));
    for (const QJsonValue &value : sections)
        song.sections.append(SongSection::fromJson(value.toObject()));
    const QJsonArray sequence = toArray(query.value(5));
    for (const QJsonValue &value : sequence)
        song.sequence.append(value.toString());
    song.provenance = Provenance::fromJson(toObject(query.value(6)));
    song.updatedAt = toDateTime(query.value(7));
    return song;
}

MediaAsset mediaFromQuery(const QSqlQuery &query)
{
    MediaAsset asset;
    asset.id = query.value(0).toString();
    asset.name = query.value(1).toString();
    asset.kind = query.value(2).toString();
    asset.path = query.value(3).toString();
    asset.managed = query.value(4).toBool();
    asset.size = query.value(5).toLongLong();
    asset.durationMs = query.value(6).toLongLong();
    asset.width = query.value(7).toInt();
    asset.height = query.value(8).toInt();
    asset.videoCodec = query.value(9).toString();
    asset.audioCodec = query.value(10).toString();
    asset.provenance = Provenance::fromJson(toObject(query.value(11)));
    asset.importedAt = toDateTime(query.value(12));
    asset.updatedAt = toDateTime(query.value(13));
    return asset;
}

BibleTranslation translationFromQuery(const QSqlQuery &query)
{
    BibleTranslation translation;
    translation.id = query.value(0).toString();
    translation.name = query.value(1).toString();
    translation.abbreviation = query.value(2).toString();
    translation.language = query.value(3).toString();
    const QJsonArray books = toArray(query.value(4));
    for (const QJsonValue &value : books) {
        const QJsonObject object = value.toObject();
        BibleBook book;
        book.number = object.value(QStringLiteral("number")).toInt();
        book.osis = object.value(QStringLiteral("osis")).toString();
        book.name = object.value(QStringLiteral("name")).toString();
        book.chapterCount = object.value(QStringLiteral("chapters")).toInt();
        translation.books.append(book);
    }
    translation.verseCount = query.value(5).toInt();
    translation.provenance = Provenance::fromJson(toObject(query.value(6)));
    translation.importedAt = toDateTime(query.value(7));
    return translation;
}

const QString kSongColumns = QStringLiteral("id, title, author, copyright, sections, sequence, provenance, updated_at");
const QString kMediaColumns = QStringLiteral(
    "id, name, kind, path, managed, size, duration_ms, width, height, video_codec, audio_codec, provenance, imported_at, updated_at");
const QString kTranslationColumns = QStringLiteral("id, name, abbreviation, language, books, verse_count, provenance, imported_at");

} // namespace

Library::Library(QObject *parent)
    : QObject(parent)
{
}

Library::~Library()
{
    close();
}

bool Library::fail(const QString &context, const QString &detail) const
{
    m_lastError = tr("%1 : %2").arg(context, detail);
    return false;
}

bool Library::open(const QString &directory)
{
    close();
    m_lastError.clear();
    m_directory = directory;

    if (!QDir().mkpath(mediaDirectory()))
        return fail(tr("Bibliothèque"), tr("impossible de créer le dossier %1").arg(mediaDirectory()));

    if (!m_database.open(QDir(directory).filePath(QStringLiteral("lyne-studio.sqlite")))) {
        m_lastError = m_database.lastError();
        return false;
    }

    ensureBuiltinThemes();
    return true;
}

void Library::close()
{
    m_database.close();
}

QString Library::mediaDirectory() const
{
    return QDir(m_directory).filePath(QStringLiteral("medias"));
}

// --- Réglages -------------------------------------------------------------------

QString Library::setting(const QString &key, const QString &fallback) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT value FROM settings WHERE key = ?"));
    query.addBindValue(key);
    if (query.exec() && query.next())
        return query.value(0).toString();
    return fallback;
}

bool Library::setSetting(const QString &key, const QString &value)
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("INSERT INTO settings (key, value) VALUES (?, ?) "
                                 "ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
    query.addBindValue(key);
    query.addBindValue(text(value));
    return query.exec() || fail(tr("Réglage « %1 »").arg(key), query.lastError().text());
}

QJsonObject Library::settingObject(const QString &key) const
{
    return QJsonDocument::fromJson(setting(key).toUtf8()).object();
}

bool Library::setSettingObject(const QString &key, const QJsonObject &value)
{
    return setSetting(key, toText(value));
}

// --- Thèmes ----------------------------------------------------------------------

void Library::ensureBuiltinThemes()
{
    // Les gabarits fournis sont réécrits à chaque ouverture : ils suivent la
    // version du logiciel. Pour les personnaliser, on les duplique.
    const auto builtins = builtinThemes();
    for (const Theme &theme : builtins) {
        QSqlQuery query(m_database.handle());
        query.prepare(QStringLiteral("INSERT INTO themes (id, name, style, builtin, updated_at) VALUES (?, ?, ?, 1, ?) "
                                     "ON CONFLICT(id) DO UPDATE SET name = excluded.name, style = excluded.style, builtin = 1"));
        query.addBindValue(theme.id);
        query.addBindValue(theme.name);
        query.addBindValue(toText(theme.style));
        query.addBindValue(nowText());
        query.exec();
    }
}

QList<Theme> Library::themes() const
{
    QList<Theme> list;
    QSqlQuery query(m_database.handle());
    query.exec(QStringLiteral("SELECT id, name, style, builtin, updated_at FROM themes ORDER BY builtin DESC, name COLLATE NOCASE"));
    while (query.next()) {
        Theme theme;
        theme.id = query.value(0).toString();
        theme.name = query.value(1).toString();
        theme.style = toObject(query.value(2));
        theme.builtin = query.value(3).toBool();
        theme.updatedAt = toDateTime(query.value(4));
        list.append(theme);
    }
    return list;
}

Theme Library::theme(const QString &id) const
{
    Theme theme;
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT id, name, style, builtin, updated_at FROM themes WHERE id = ?"));
    query.addBindValue(id);
    if (query.exec() && query.next()) {
        theme.id = query.value(0).toString();
        theme.name = query.value(1).toString();
        theme.style = toObject(query.value(2));
        theme.builtin = query.value(3).toBool();
        theme.updatedAt = toDateTime(query.value(4));
    }
    return theme;
}

bool Library::saveTheme(Theme &theme)
{
    if (theme.name.trimmed().isEmpty())
        return fail(tr("Thème"), tr("le nom est obligatoire"));

    const Theme existing = theme.id.isEmpty() ? Theme() : this->theme(theme.id);
    if (existing.builtin)
        return fail(tr("Thème « %1 »").arg(existing.name), tr("un thème fourni ne se modifie pas ; dupliquez-le"));
    if (theme.id.isEmpty())
        theme.id = newId();
    theme.builtin = false;
    theme.updatedAt = QDateTime::currentDateTime();

    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("INSERT INTO themes (id, name, style, builtin, updated_at) VALUES (?, ?, ?, 0, ?) "
                                 "ON CONFLICT(id) DO UPDATE SET name = excluded.name, style = excluded.style, "
                                 "updated_at = excluded.updated_at"));
    query.addBindValue(theme.id);
    query.addBindValue(theme.name.trimmed());
    query.addBindValue(toText(theme.style));
    query.addBindValue(nowText());
    if (!query.exec())
        return fail(tr("Thème « %1 »").arg(theme.name), query.lastError().text());

    emit themesChanged();
    return true;
}

bool Library::deleteTheme(const QString &id)
{
    const Theme existing = theme(id);
    if (existing.id.isEmpty())
        return fail(tr("Thème"), tr("introuvable"));
    if (existing.builtin)
        return fail(tr("Thème « %1 »").arg(existing.name), tr("un thème fourni ne se supprime pas"));

    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("DELETE FROM themes WHERE id = ? AND builtin = 0"));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Thème « %1 »").arg(existing.name), query.lastError().text());

    emit themesChanged();
    return true;
}

QString Library::defaultThemeId() const
{
    return themes::kNight;
}

// --- Médias ----------------------------------------------------------------------

QList<MediaAsset> Library::media(const QString &search) const
{
    QList<MediaAsset> list;
    QSqlQuery query(m_database.handle());
    const QString term = search.trimmed();
    if (term.isEmpty()) {
        query.prepare(QStringLiteral("SELECT %1 FROM media ORDER BY name COLLATE NOCASE").arg(kMediaColumns));
    } else {
        query.prepare(QStringLiteral("SELECT %1 FROM media WHERE name LIKE ? ESCAPE '\\' ORDER BY name COLLATE NOCASE")
                          .arg(kMediaColumns));
        query.addBindValue(QLatin1Char('%') + escapeLike(term) + QLatin1Char('%'));
    }
    query.exec();
    while (query.next())
        list.append(mediaFromQuery(query));
    return list;
}

MediaAsset Library::mediaAsset(const QString &id) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT %1 FROM media WHERE id = ?").arg(kMediaColumns));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return mediaFromQuery(query);
    return {};
}

bool Library::saveMedia(MediaAsset &asset)
{
    if (asset.path.isEmpty())
        return fail(tr("Média"), tr("chemin de fichier manquant"));
    if (asset.id.isEmpty())
        asset.id = newId();
    if (!asset.importedAt.isValid())
        asset.importedAt = QDateTime::currentDateTime();
    asset.updatedAt = QDateTime::currentDateTime();

    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral(
        "INSERT INTO media (id, name, kind, path, managed, size, duration_ms, width, height, video_codec, audio_codec, "
        "provenance, imported_at, updated_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET name = excluded.name, kind = excluded.kind, path = excluded.path, "
        "managed = excluded.managed, size = excluded.size, duration_ms = excluded.duration_ms, width = excluded.width, "
        "height = excluded.height, video_codec = excluded.video_codec, audio_codec = excluded.audio_codec, "
        "provenance = excluded.provenance, updated_at = excluded.updated_at"));
    query.addBindValue(asset.id);
    query.addBindValue(text(asset.name));
    query.addBindValue(text(asset.kind));
    query.addBindValue(asset.path);
    query.addBindValue(asset.managed ? 1 : 0);
    query.addBindValue(asset.size);
    query.addBindValue(asset.durationMs);
    query.addBindValue(asset.width);
    query.addBindValue(asset.height);
    query.addBindValue(text(asset.videoCodec));
    query.addBindValue(text(asset.audioCodec));
    query.addBindValue(toText(asset.provenance.toJson()));
    query.addBindValue(asset.importedAt.toUTC().toString(Qt::ISODateWithMs));
    query.addBindValue(nowText());
    if (!query.exec())
        return fail(tr("Média « %1 »").arg(asset.name), query.lastError().text());

    emit mediaChanged();
    return true;
}

bool Library::deleteMedia(const QString &id)
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("DELETE FROM media WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Média"), query.lastError().text());
    emit mediaChanged();
    return true;
}

// --- Chants ----------------------------------------------------------------------

QList<Song> Library::songs(const QString &search) const
{
    QList<Song> list;
    QSqlQuery query(m_database.handle());
    const QString term = normalizeForSearch(search);
    if (term.isEmpty()) {
        query.prepare(QStringLiteral("SELECT %1 FROM songs ORDER BY title COLLATE NOCASE").arg(kSongColumns));
    } else {
        query.prepare(QStringLiteral("SELECT %1 FROM songs WHERE search_text LIKE ? ESCAPE '\\' ORDER BY title COLLATE NOCASE")
                          .arg(kSongColumns));
        query.addBindValue(QLatin1Char('%') + escapeLike(term) + QLatin1Char('%'));
    }
    query.exec();
    while (query.next())
        list.append(songFromQuery(query));
    return list;
}

Song Library::song(const QString &id) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT %1 FROM songs WHERE id = ?").arg(kSongColumns));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return songFromQuery(query);
    return {};
}

bool Library::saveSong(Song &song)
{
    if (song.title.trimmed().isEmpty())
        return fail(tr("Chant"), tr("le titre est obligatoire"));
    if (song.id.isEmpty())
        song.id = newId();
    song.title = song.title.trimmed();
    song.updatedAt = QDateTime::currentDateTime();

    QJsonArray sections;
    QStringList words { song.title, song.author };
    for (SongSection &section : song.sections) {
        if (section.id.isEmpty())
            section.id = newId();
        sections.append(section.toJson());
        words << section.text;
    }

    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral(
        "INSERT INTO songs (id, title, author, copyright, sections, sequence, search_text, provenance, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET title = excluded.title, author = excluded.author, copyright = excluded.copyright, "
        "sections = excluded.sections, sequence = excluded.sequence, search_text = excluded.search_text, "
        "provenance = excluded.provenance, updated_at = excluded.updated_at"));
    query.addBindValue(song.id);
    query.addBindValue(song.title);
    query.addBindValue(text(song.author));
    query.addBindValue(text(song.copyright));
    query.addBindValue(toText(sections));
    query.addBindValue(toText(QJsonArray::fromStringList(song.sequence)));
    query.addBindValue(normalizeForSearch(words.join(QLatin1Char(' '))));
    query.addBindValue(toText(song.provenance.toJson()));
    query.addBindValue(nowText());
    if (!query.exec())
        return fail(tr("Chant « %1 »").arg(song.title), query.lastError().text());

    emit songsChanged();
    return true;
}

bool Library::deleteSong(const QString &id)
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("DELETE FROM songs WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Chant"), query.lastError().text());
    emit songsChanged();
    return true;
}

// --- Bible -----------------------------------------------------------------------

QList<BibleTranslation> Library::translations() const
{
    QList<BibleTranslation> list;
    QSqlQuery query(m_database.handle());
    query.exec(QStringLiteral("SELECT %1 FROM bible_translations ORDER BY name COLLATE NOCASE").arg(kTranslationColumns));
    while (query.next())
        list.append(translationFromQuery(query));
    return list;
}

BibleTranslation Library::translation(const QString &id) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT %1 FROM bible_translations WHERE id = ?").arg(kTranslationColumns));
    query.addBindValue(id);
    if (query.exec() && query.next())
        return translationFromQuery(query);
    return {};
}

bool Library::importTranslation(BibleTranslation &translation, const QList<BibleVerse> &verses)
{
    if (translation.name.trimmed().isEmpty())
        return fail(tr("Traduction biblique"), tr("le nom est obligatoire"));
    if (verses.isEmpty())
        return fail(tr("Traduction « %1 »").arg(translation.name), tr("aucun verset à importer"));
    if (translation.id.isEmpty())
        translation.id = newId();
    translation.importedAt = QDateTime::currentDateTime();
    translation.verseCount = int(verses.size());

    QJsonArray books;
    for (const BibleBook &book : translation.books) {
        books.append(QJsonObject {
            { QStringLiteral("number"), book.number },
            { QStringLiteral("osis"), book.osis },
            { QStringLiteral("name"), book.name },
            { QStringLiteral("chapters"), book.chapterCount },
        });
    }

    QSqlDatabase db = m_database.handle();
    if (!db.transaction())
        return fail(tr("Traduction « %1 »").arg(translation.name), db.lastError().text());

    // Tout ou rien : une traduction à moitié importée serait pire qu'une absence.
    const auto abort = [&](const QSqlQuery &failed) {
        const QString detail = failed.lastError().text();
        db.rollback();
        return fail(tr("Traduction « %1 »").arg(translation.name), detail);
    };

    QSqlQuery remove(db);
    remove.prepare(QStringLiteral("DELETE FROM bible_translations WHERE id = ?"));
    remove.addBindValue(translation.id);
    if (!remove.exec())
        return abort(remove);

    QSqlQuery insert(db);
    insert.prepare(QStringLiteral("INSERT INTO bible_translations (id, name, abbreviation, language, books, verse_count, "
                                  "provenance, imported_at) VALUES (?, ?, ?, ?, ?, ?, ?, ?)"));
    insert.addBindValue(translation.id);
    insert.addBindValue(translation.name.trimmed());
    insert.addBindValue(text(translation.abbreviation));
    insert.addBindValue(text(translation.language));
    insert.addBindValue(toText(books));
    insert.addBindValue(translation.verseCount);
    insert.addBindValue(toText(translation.provenance.toJson()));
    insert.addBindValue(nowText());
    if (!insert.exec())
        return abort(insert);

    QSqlQuery verseInsert(db);
    verseInsert.prepare(QStringLiteral("INSERT INTO bible_verses (translation_id, book, chapter, verse, text) VALUES (?, ?, ?, ?, ?)"));
    for (const BibleVerse &verse : verses) {
        verseInsert.bindValue(0, translation.id);
        verseInsert.bindValue(1, verse.book);
        verseInsert.bindValue(2, verse.chapter);
        verseInsert.bindValue(3, verse.verse);
        verseInsert.bindValue(4, text(verse.text));
        if (!verseInsert.exec())
            return abort(verseInsert);
    }

    if (!db.commit()) {
        const QString detail = db.lastError().text();
        db.rollback();
        return fail(tr("Traduction « %1 »").arg(translation.name), detail);
    }

    emit bibleChanged();
    return true;
}

bool Library::deleteTranslation(const QString &id)
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("DELETE FROM bible_translations WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Traduction biblique"), query.lastError().text());
    emit bibleChanged();
    return true;
}

QList<BibleVerse> Library::verses(const QString &translationId, int book, int chapter, int fromVerse, int toVerse) const
{
    QList<BibleVerse> list;
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT book, chapter, verse, text FROM bible_verses "
                                 "WHERE translation_id = ? AND book = ? AND chapter = ? AND verse BETWEEN ? AND ? ORDER BY verse"));
    query.addBindValue(translationId);
    query.addBindValue(book);
    query.addBindValue(chapter);
    query.addBindValue(fromVerse);
    query.addBindValue(toVerse);
    query.exec();
    while (query.next())
        list.append({ query.value(0).toInt(), query.value(1).toInt(), query.value(2).toInt(), query.value(3).toString() });
    return list;
}

int Library::verseCount(const QString &translationId, int book, int chapter) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT MAX(verse) FROM bible_verses WHERE translation_id = ? AND book = ? AND chapter = ?"));
    query.addBindValue(translationId);
    query.addBindValue(book);
    query.addBindValue(chapter);
    return (query.exec() && query.next()) ? query.value(0).toInt() : 0;
}

QList<BibleVerse> Library::versesBetween(const QString &translationId, int book, int chapterFrom, int verseFrom, int chapterTo,
                                         int verseTo) const
{
    QList<BibleVerse> list;
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT book, chapter, verse, text FROM bible_verses WHERE translation_id = ? AND book = ? "
                                 "AND (chapter > ? OR (chapter = ? AND verse >= ?)) AND (chapter < ? OR (chapter = ? AND verse <= ?)) "
                                 "ORDER BY chapter, verse"));
    query.addBindValue(translationId);
    query.addBindValue(book);
    query.addBindValue(chapterFrom);
    query.addBindValue(chapterFrom);
    query.addBindValue(qMax(1, verseFrom));
    query.addBindValue(chapterTo);
    query.addBindValue(chapterTo);
    query.addBindValue(verseTo > 0 ? verseTo : 9999);
    query.exec();
    while (query.next())
        list.append({ query.value(0).toInt(), query.value(1).toInt(), query.value(2).toInt(), query.value(3).toString() });
    return list;
}

QList<int> Library::chapterVerseCounts(const QString &translationId, int book) const
{
    QList<int> counts;
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT chapter, COUNT(*) FROM bible_verses WHERE translation_id = ? AND book = ? "
                                 "GROUP BY chapter ORDER BY chapter"));
    query.addBindValue(translationId);
    query.addBindValue(book);
    query.exec();
    while (query.next()) {
        const int chapter = query.value(0).toInt();
        while (counts.size() < chapter - 1)
            counts.append(0);   // chapitre absent de la traduction
        counts.append(query.value(1).toInt());
    }
    return counts;
}

QList<BibleVerse> Library::searchVerses(const QString &translationId, const QString &text, int limit) const
{
    QList<BibleVerse> list;
    const QString term = text.trimmed();
    if (term.size() < 2)
        return list;

    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT book, chapter, verse, text FROM bible_verses "
                                 "WHERE translation_id = ? AND text LIKE ? ESCAPE '\\' ORDER BY book, chapter, verse LIMIT ?"));
    query.addBindValue(translationId);
    query.addBindValue(QLatin1Char('%') + escapeLike(term) + QLatin1Char('%'));
    query.addBindValue(limit);
    query.exec();
    while (query.next())
        list.append({ query.value(0).toInt(), query.value(1).toInt(), query.value(2).toInt(), query.value(3).toString() });
    return list;
}

// --- Services --------------------------------------------------------------------

QList<ServiceSummary> Library::services() const
{
    QList<ServiceSummary> list;
    QSqlQuery query(m_database.handle());
    query.exec(QStringLiteral("SELECT id, name, service_date, status, item_count, updated_at, revision FROM services ORDER BY updated_at DESC"));
    while (query.next()) {
        ServiceSummary summary;
        summary.id = query.value(0).toString();
        summary.name = query.value(1).toString();
        summary.date = QDate::fromString(query.value(2).toString(), Qt::ISODate);
        summary.status = query.value(3).toString();
        summary.itemCount = query.value(4).toInt();
        summary.updatedAt = toDateTime(query.value(5));
        summary.revision = query.value(6).toInt();
        list.append(summary);
    }
    return list;
}

bool Library::hasService(const QString &id) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT 1 FROM services WHERE id = ?"));
    query.addBindValue(id);
    return query.exec() && query.next();
}

Service Library::service(const QString &id) const
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("SELECT document, revision, created_at, updated_at FROM services WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec() || !query.next())
        return {};

    Service service = Service::fromJson(toObject(query.value(0)));
    service.id = id;
    service.revision = query.value(1).toInt();
    service.createdAt = toDateTime(query.value(2));
    service.updatedAt = toDateTime(query.value(3));
    return service;
}

bool Library::saveService(Service &service)
{
    if (service.name.trimmed().isEmpty())
        return fail(tr("Service"), tr("le nom est obligatoire"));
    if (service.id.isEmpty())
        service.id = newId();
    service.name = service.name.trimmed();

    const QString now = nowText();
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral(
        "INSERT INTO services (id, name, service_date, status, item_count, document, revision, created_at, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, 1, ?, ?) "
        "ON CONFLICT(id) DO UPDATE SET name = excluded.name, service_date = excluded.service_date, status = excluded.status, "
        "item_count = excluded.item_count, document = excluded.document, revision = services.revision + 1, "
        "updated_at = excluded.updated_at"));
    query.addBindValue(service.id);
    query.addBindValue(service.name);
    query.addBindValue(text(service.date.isValid() ? service.date.toString(Qt::ISODate) : QString()));
    query.addBindValue(text(service.status));
    query.addBindValue(int(service.items.size()));
    query.addBindValue(toText(service.toJson()));
    query.addBindValue(now);
    query.addBindValue(now);
    if (!query.exec())
        return fail(tr("Service « %1 »").arg(service.name), query.lastError().text());

    QSqlQuery read(m_database.handle());
    read.prepare(QStringLiteral("SELECT revision, created_at, updated_at FROM services WHERE id = ?"));
    read.addBindValue(service.id);
    if (read.exec() && read.next()) {
        service.revision = read.value(0).toInt();
        service.createdAt = toDateTime(read.value(1));
        service.updatedAt = toDateTime(read.value(2));
    }

    emit servicesChanged();
    return true;
}

bool Library::deleteService(const QString &id)
{
    QSqlQuery query(m_database.handle());
    query.prepare(QStringLiteral("DELETE FROM services WHERE id = ?"));
    query.addBindValue(id);
    if (!query.exec())
        return fail(tr("Service"), query.lastError().text());
    emit servicesChanged();
    return true;
}

} // namespace lyne
