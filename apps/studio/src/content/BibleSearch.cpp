#include "content/BibleSearch.h"

#include "core/TextUtils.h"

#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace lyne {

namespace {

// Le terme se trouve-t-il dans le texte au début d'un mot ? (formes de recherche : mots séparés par une espace)
bool atWordStart(const QString &folded, const QString &term)
{
    qsizetype from = 0;
    while (true) {
        const qsizetype at = folded.indexOf(term, from);
        if (at < 0)
            return false;
        if (at == 0 || folded.at(at - 1) == QLatin1Char(' '))
            return true;
        from = at + 1;
    }
}

} // namespace

bool BibleIndex::load(const QString &databasePath, const QString &translationId, QString *error)
{
    const QString connection = QStringLiteral("lyne-bible-index-") + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool ok = false;
    QList<BibleVerse> verses;
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        db.setDatabaseName(databasePath);
        db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        if (db.open()) {
            QSqlQuery query(db);
            query.setForwardOnly(true);
            query.prepare(QStringLiteral("SELECT book, chapter, verse, text FROM bible_verses WHERE translation_id = ? "
                                         "ORDER BY book, chapter, verse"));
            query.addBindValue(translationId);
            ok = query.exec();
            while (ok && query.next())
                verses.append({ query.value(0).toInt(), query.value(1).toInt(), query.value(2).toInt(), query.value(3).toString() });
            if (!ok && error)
                *error = query.lastError().text();
        } else if (error) {
            *error = db.lastError().text();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(connection);
    if (ok)
        add(translationId, verses);
    return ok;
}

void BibleIndex::add(const QString &translationId, const QList<BibleVerse> &verses)
{
    QList<Entry> entries;
    entries.reserve(verses.size());
    for (const BibleVerse &verse : verses)
        entries.append({ verse.book, verse.chapter, verse.verse, verse.text, normalizeForSearch(verse.text) });
    m_translations.insert(translationId, entries);
}

QStringList BibleIndex::terms(const QString &query)
{
    QStringList terms;
    // Les expressions entre guillemets (droits, typographiques ou français) se cherchent telles quelles.
    static const QRegularExpression quoted(QStringLiteral("[\\x{22}\\x{201C}\\x{00AB}]([^\\x{22}\\x{201D}\\x{00BB}]+)[\\x{22}\\x{201D}\\x{00BB}]"));
    QString rest = query;
    auto match = quoted.globalMatch(query);
    while (match.hasNext()) {
        const QRegularExpressionMatch found = match.next();
        const QString phrase = normalizeForSearch(found.captured(1));
        if (!phrase.isEmpty() && !terms.contains(phrase))
            terms << phrase;
        rest.replace(found.captured(0), QStringLiteral(" "));
    }
    for (const QString &word : normalizeForSearch(rest).split(QLatin1Char(' '), Qt::SkipEmptyParts)) {
        if (!terms.contains(word))
            terms << word;
    }
    return terms;
}

BibleIndex::Result BibleIndex::search(const QString &query, const QStringList &translationIds, int limit, int book) const
{
    Result result;
    const QStringList wanted = terms(query);
    // Une lettre seule correspondrait à presque tout : on attend au moins deux caractères utiles.
    int useful = 0;
    for (const QString &term : wanted)
        useful = qMax(useful, int(term.size()));
    if (wanted.isEmpty() || useful < 2)
        return result;

    for (const QString &translationId : translationIds) {
        const auto entries = m_translations.constFind(translationId);
        if (entries == m_translations.constEnd())
            continue;
        for (const Entry &entry : *entries) {
            if (book > 0 && entry.book != book)
                continue;
            bool all = true;
            for (const QString &term : wanted) {
                if (!atWordStart(entry.folded, term)) {
                    all = false;
                    break;
                }
            }
            if (!all)
                continue;
            ++result.total;
            if (result.hits.size() < limit)
                result.hits.append({ translationId, entry.book, entry.chapter, entry.verse, entry.text });
        }
    }
    return result;
}

QString BibleIndex::highlight(const QString &text, const QStringList &terms)
{
    // Les mots d'une expression se soulignent comme les mots isolés.
    QStringList words;
    for (const QString &term : terms)
        words += term.split(QLatin1Char(' '), Qt::SkipEmptyParts);

    static const QRegularExpression word(QStringLiteral("[\\p{L}\\p{N}]+"));
    QString rich;
    qsizetype last = 0;
    auto match = word.globalMatch(text);
    while (match.hasNext()) {
        const QRegularExpressionMatch found = match.next();
        rich += text.mid(last, found.capturedStart() - last).toHtmlEscaped();
        const QString folded = normalizeForSearch(found.captured());
        bool hit = false;
        for (const QString &wanted : std::as_const(words))
            hit = hit || folded.startsWith(wanted);
        rich += hit ? QStringLiteral("<b>") + found.captured().toHtmlEscaped() + QStringLiteral("</b>") : found.captured().toHtmlEscaped();
        last = found.capturedEnd();
    }
    rich += text.mid(last).toHtmlEscaped();
    return rich;
}

// --- Recherche hors du fil de l'interface -------------------------------------------------------------------

class BibleSearchWorker : public QObject
{
    Q_OBJECT

public:
    BibleSearchWorker(const QString &databasePath, std::atomic<int> *latest)
        : m_databasePath(databasePath)
        , m_latest(latest)
    {
    }

public slots:
    void search(int request, const QString &query, const QStringList &translationIds, int limit, int book)
    {
        if (request != m_latest->load())
            return;   // une demande plus récente attend déjà : celle-ci ne servirait à rien
        QElapsedTimer clock;
        clock.start();
        for (const QString &translationId : translationIds) {
            if (!m_index.has(translationId))
                m_index.load(m_databasePath, translationId);
        }
        const BibleIndex::Result result = m_index.search(query, translationIds, limit, book);
        emit finished(request, result.hits, result.total, int(clock.elapsed()));
    }

    void invalidate() { m_index.clear(); }

signals:
    void finished(int request, const QList<lyne::BibleHit> &hits, int total, int elapsedMs);

private:
    QString m_databasePath;
    std::atomic<int> *m_latest = nullptr;
    BibleIndex m_index;
};

BibleSearch::BibleSearch(const QString &databasePath, QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<lyne::BibleHit>();
    qRegisterMetaType<QList<lyne::BibleHit>>();
    m_worker = new BibleSearchWorker(databasePath, &m_latest);
    m_worker->moveToThread(&m_thread);
    connect(&m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &BibleSearchWorker::finished, this, &BibleSearch::finished);
    m_thread.setObjectName(QStringLiteral("lyne-bible-search"));
    m_thread.start(QThread::LowPriority);   // jamais devant le rendu du direct
}

BibleSearch::~BibleSearch()
{
    m_thread.quit();
    m_thread.wait(3000);
}

int BibleSearch::search(const QString &query, const QStringList &translationIds, int limit, int book)
{
    const int request = ++m_latest;
    QMetaObject::invokeMethod(m_worker, "search", Qt::QueuedConnection, Q_ARG(int, request), Q_ARG(QString, query),
                              Q_ARG(QStringList, translationIds), Q_ARG(int, limit), Q_ARG(int, book));
    return request;
}

void BibleSearch::invalidate()
{
    QMetaObject::invokeMethod(m_worker, "invalidate", Qt::QueuedConnection);
}

} // namespace lyne

#include "BibleSearch.moc"
