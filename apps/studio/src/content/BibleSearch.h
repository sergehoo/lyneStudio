#pragma once

#include "data/Model.h"

#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QThread>

#include <atomic>

namespace lyne {

struct BibleHit {
    QString translationId;
    int book = 0;
    int chapter = 0;
    int verse = 0;
    QString text;
};

// Index des versets en mémoire, pour chercher des mots dans les traductions installées.
//
// Le texte de chaque verset y est gardé sous sa forme de recherche (minuscules, sans accents) : la
// recherche ne dépend ni de la casse ni des accents, et ne touche pas à la base pendant qu'on tape.
// Tout se passe sur le poste : aucun texte ne sort, aucune connexion n'est nécessaire.
class BibleIndex
{
public:
    struct Result {
        QList<BibleHit> hits;   // dans l'ordre des livres, au plus `limit`
        int total = 0;          // nombre de versets qui correspondent, limite non comprise
    };

    // Lit les versets d'une traduction dans la base locale, par une connexion propre au fil appelant.
    bool load(const QString &databasePath, const QString &translationId, QString *error = nullptr);
    void add(const QString &translationId, const QList<BibleVerse> &verses);
    void clear() { m_translations.clear(); }
    bool has(const QString &translationId) const { return m_translations.contains(translationId); }
    int verseCount(const QString &translationId) const { return int(m_translations.value(translationId).size()); }

    // Chaque mot demandé doit commencer un mot du verset (« aim » trouve « aimé », pas « réclaima ») ;
    // une expression entre guillemets doit s'y trouver telle quelle. `book` > 0 : dans ce livre seulement.
    Result search(const QString &query, const QStringList &translationIds, int limit, int book = 0) const;

    // Mots et expressions d'une demande, sous leur forme de recherche.
    static QStringList terms(const QString &query);
    // Le texte d'un verset avec les mots trouvés entre <b> et </b>, prêt pour un affichage en texte enrichi.
    static QString highlight(const QString &text, const QStringList &terms);

private:
    struct Entry {
        int book = 0;
        int chapter = 0;
        int verse = 0;
        QString text;
        QString folded;
    };
    QHash<QString, QList<Entry>> m_translations;
};

class BibleSearchWorker;

// La même recherche, hors du fil de l'interface : taper dans le champ ne retarde jamais une image du
// direct. Seule la demande la plus récente rend un résultat ; les précédentes sont abandonnées.
class BibleSearch : public QObject
{
    Q_OBJECT

public:
    explicit BibleSearch(const QString &databasePath, QObject *parent = nullptr);
    ~BibleSearch() override;

    // Rend le numéro de la demande ; le résultat arrive par `finished` avec ce numéro.
    int search(const QString &query, const QStringList &translationIds, int limit = 200, int book = 0);
    // La bibliothèque a changé (import, retrait) : l'index sera relu à la prochaine demande.
    void invalidate();

signals:
    void finished(int request, const QList<lyne::BibleHit> &hits, int total, int elapsedMs);

private:
    QThread m_thread;
    BibleSearchWorker *m_worker = nullptr;
    std::atomic<int> m_latest { 0 };
};

} // namespace lyne

Q_DECLARE_METATYPE(lyne::BibleHit)
