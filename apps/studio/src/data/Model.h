#pragma once

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

// Entités de la bibliothèque locale et des services. Structures simples,
// sans dépendance à l'interface : elles sont lues et écrites par Library et
// sérialisées en JSON pour le stockage, l'annulation et l'export.

namespace lyne {

// Identifiant stable (UUID sans accolades), utilisable comme clé de synchronisation.
QString newId();

// D'où vient un contenu importé et ce qu'on a le droit d'en faire.
struct Provenance {
    QString source;        // origine déclarée : fichier, éditeur, auteur…
    QString license;       // licence ou autorisation, en clair
    QString rightsStatus = QStringLiteral("unknown");  // unknown, owned, licensed, public-domain

    QJsonObject toJson() const;
    static Provenance fromJson(const QJsonObject &object);
    bool operator==(const Provenance &) const = default;
};

QString rightsStatusLabel(const QString &status);

struct Theme {
    QString id;
    QString name;
    QJsonObject style;
    bool builtin = false;
    QDateTime updatedAt;
};

struct MediaAsset {
    QString id;
    QString name;
    QString kind;          // video, audio, image
    QString path;          // chemin absolu du fichier
    bool managed = false;  // true : copie conservée dans le répertoire géré par Lyne
    qint64 size = 0;
    qint64 durationMs = 0;
    int width = 0;
    int height = 0;
    QString videoCodec;
    QString audioCodec;
    Provenance provenance;
    QDateTime importedAt;
    QDateTime updatedAt;
    QString folder;        // dossier de rangement dans la bibliothèque (propre à ce poste) ; vide : aucun

    bool exists() const;   // le fichier est-il encore à son emplacement ?
};

// Liste de lecture : des médias dans un ordre, à envoyer au déroulé d'un geste, enchaînés.
struct Playlist {
    QString id;
    QString name;
    QStringList mediaIds;
    QDateTime createdAt;
    QDateTime updatedAt;
};

struct SongSection {
    QString id;
    QString kind;          // verse, chorus, bridge, prechorus, intro, outro, tag, other
    QString label;         // « Couplet 1 », « Refrain »…
    QString text;

    QJsonObject toJson() const;
    static SongSection fromJson(const QJsonObject &object);
    bool operator==(const SongSection &) const = default;
};

struct Song {
    QString id;
    QString title;
    QString author;
    QString copyright;
    QList<SongSection> sections;
    QStringList sequence;  // ordre de présentation : identifiants de sections, répétitions permises
    Provenance provenance;
    QDateTime updatedAt;

    const SongSection *section(const QString &sectionId) const;
    // Sections dans l'ordre de présentation (toutes, dans l'ordre de saisie, si aucun ordre n'est défini).
    QList<SongSection> orderedSections() const;
};

struct BibleBook {
    int number = 0;        // 1 à 66, ordre canonique protestant
    QString osis;          // identifiant OSIS : Gen, Exod, … Rev
    QString name;          // nom donné par la traduction importée
    int chapterCount = 0;
};

struct BibleTranslation {
    QString id;
    QString name;
    QString abbreviation;
    QString language;
    QList<BibleBook> books;
    Provenance provenance;
    QDateTime importedAt;
    int verseCount = 0;

    const BibleBook *book(int number) const;
};

struct BibleVerse {
    int book = 0;
    int chapter = 0;
    int verse = 0;
    QString text;
};

struct Slide {
    QString id;
    QString label;         // repère pour l'opérateur : « Couplet 1 », « Jean 3:16 »…
    QJsonObject content;   // fond et objets, voir docs/formats/diapositive.md
    QString notes;         // notes de scène

    QJsonObject toJson() const;
    static Slide fromJson(const QJsonObject &object);
};

struct ServiceItem {
    QString id;
    QString kind;          // section, song, bible, announcement, media, countdown, free
    QString title;
    QString notes;         // notes de régie
    QString themeId;       // vide : thème du service
    bool hidden = false;
    int durationSec = 0;   // durée prévue, 0 si non renseignée
    QJsonObject payload;   // données propres au type (référence biblique, média, durée du compte à rebours…)
    QList<Slide> slides;

    QJsonObject toJson() const;
    static ServiceItem fromJson(const QJsonObject &object);
};

struct Service {
    static constexpr int kSchema = 1;

    QString id;
    QString name;
    QDate date;
    QString status = QStringLiteral("preparation");  // preparation, live, done
    QString themeId;
    QString notes;
    QList<ServiceItem> items;
    QDateTime createdAt;
    QDateTime updatedAt;
    int revision = 1;      // incrémentée à chaque enregistrement

    QJsonObject toJson() const;
    static Service fromJson(const QJsonObject &object);

    int indexOfItem(const QString &itemId) const;
    int totalSlides() const;
};

// Résumé d'un service pour les listes, sans charger son contenu.
struct ServiceSummary {
    QString id;
    QString name;
    QDate date;
    QString status;
    int itemCount = 0;
    QDateTime updatedAt;
    int revision = 0;      // change à chaque enregistrement
};

QString serviceStatusLabel(const QString &status);
QString itemKindLabel(const QString &kind);

// Repères qu'une organisation pose sur un contenu de sa bibliothèque pour le retrouver :
// favori, mots-clés, langue, catégorie. `kind` : « song », « media », « item » (élément
// gardé) ou « template » (modèle de titre).
struct ContentMark {
    QString kind;
    QString id;
    bool favorite = false;
    QStringList tags;
    QString language;
    QString category;

    bool isEmpty() const { return !favorite && tags.isEmpty() && language.isEmpty() && category.isEmpty(); }
};

// Mots-clés tels qu'ils sont gardés : sans espaces superflus, sans doublon (à la casse près), sans vide.
QStringList normalizeTags(const QStringList &tags);

// Élément du déroulé gardé dans la bibliothèque pour être réutilisé : une annonce, un titre,
// un passage, un élément libre… avec la provenance et les droits qu'il portait.
struct SavedItem {
    QString id;
    ServiceItem item;
    Provenance provenance;
    QDateTime createdAt;
    QDateTime updatedAt;
};

} // namespace lyne
