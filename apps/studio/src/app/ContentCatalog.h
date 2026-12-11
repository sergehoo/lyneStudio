#pragma once

#include "data/Model.h"

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

namespace lyne {

class Library;
class LiveSession;
class ServiceDocument;
class StudioController;

// Le catalogue de la bibliothèque : tout ce que l'organisation peut remettre à
// l'antenne, au même endroit — chants, médias, éléments gardés (annonces, titres,
// sous-titres, bandeaux, versets…) et modèles de titres. On y cherche par texte
// (titre, auteur, paroles, contenu des diapositives), par type, par mot-clé, par
// langue ou par catégorie ; on y marque des favoris ; on y garde un élément du
// déroulé pour le réutiliser tel quel dans un autre service.
//
// Chaque contenu garde la provenance et les droits déclarés à son entrée dans la
// bibliothèque. Rien n'est distribué : tout reste sur le poste.
class ContentCatalog : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY filterChanged)
    // « all », « song », « media », « item » (éléments gardés) ou « template » (modèles de titres).
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY filterChanged)
    Q_PROPERTY(bool favoritesOnly READ favoritesOnly WRITE setFavoritesOnly NOTIFY filterChanged)
    Q_PROPERTY(QString tag READ tag WRITE setTag NOTIFY filterChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY resultsChanged)
    Q_PROPERTY(int total READ total NOTIFY resultsChanged)
    // Les mots-clés posés dans la bibliothèque : [{ tag, count }], les plus employés d'abord.
    Q_PROPERTY(QVariantList tags READ tags NOTIFY resultsChanged)
    Q_PROPERTY(QVariantList kinds READ kinds NOTIFY resultsChanged)

public:
    ContentCatalog(Library *library, StudioController *studio, ServiceDocument *document, LiveSession *live, QObject *parent = nullptr);

    QString query() const { return m_query; }
    void setQuery(const QString &query);
    QString kind() const { return m_kind; }
    void setKind(const QString &kind);
    bool favoritesOnly() const { return m_favoritesOnly; }
    void setFavoritesOnly(bool only);
    QString tag() const { return m_tag; }
    void setTag(const QString &tag);

    QVariantList results() const { return m_results; }
    int total() const { return int(m_results.size()); }
    QVariantList tags() const { return m_tags; }
    QVariantList kinds() const { return m_kinds; }

    // Fiche d'un contenu : { key, kind, id, title, subtitle, favorite, tags, language, category, rightsLabel… }.
    Q_INVOKABLE QVariantMap entry(const QString &kind, const QString &id) const;
    Q_INVOKABLE void toggleFavorite(const QString &kind, const QString &id);
    // Mots-clés séparés par des virgules : « Noël, enfants, accueil ».
    Q_INVOKABLE void setTags(const QString &kind, const QString &id, const QString &tags);
    Q_INVOKABLE void setLanguage(const QString &kind, const QString &id, const QString &language);
    Q_INVOKABLE void setCategory(const QString &kind, const QString &id, const QString &category);

    // Ajoute le contenu au déroulé, après l'élément sélectionné : { ok, index, message }.
    Q_INVOKABLE QVariantMap addToRundown(const QString &kind, const QString &id);
    // Garde dans la bibliothèque une copie de l'élément du déroulé, pour le réutiliser : { ok, id, message }.
    Q_INVOKABLE QVariantMap keepRundownItem(int index);
    Q_INVOKABLE bool removeKept(const QString &id);

    static QString kindLabel(const QString &kind);

signals:
    void filterChanged();
    void resultsChanged();
    void notice(const QString &level, const QString &text);

private:
    struct Entry {
        QString kind;
        QString id;
        QString title;
        QString subtitle;
        QString search;       // tout ce qui se cherche, sous sa forme de recherche
        QString rights;
        QString itemKind;     // nature d'un élément gardé (annonce, titre, passage…)
        bool addable = true;
    };

    void refresh();
    QList<Entry> collect() const;
    QVariantMap toMap(const Entry &entry, const ContentMark &mark) const;

    Library *m_library = nullptr;
    StudioController *m_studio = nullptr;
    ServiceDocument *m_document = nullptr;
    LiveSession *m_live = nullptr;

    QString m_query;
    QString m_kind = QStringLiteral("all");
    bool m_favoritesOnly = false;
    QString m_tag;
    QVariantList m_results;
    QVariantList m_tags;
    QVariantList m_kinds;
};

} // namespace lyne
