#pragma once

#include <QJsonObject>
#include <QList>
#include <QSizeF>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace lyne {

// Une ligne du rapport d'analyse d'une présentation : ce que devient un élément.
//   kept      — repris tel quel (texte, image, fond uni…) ;
//   converted — repris avec une adaptation qui garde l'apparence (puces en « • », groupe défait…) ;
//   fallback  — repris, mais l'apparence change (rotation, mise en forme mixte, police absente…) :
//               l'import aplati garde l'apparence exacte ;
//   ignored   — non repris (tableau, graphique, animation, forme sans équivalent…).
struct PptxReportLine {
    int slide = 0;            // numéro de diapositive (1…) ; 0 : la présentation entière
    QString element;          // « Titre », « Image », « Tableau »…
    QString outcome;
    QString detail;
};

// Un média contenu dans le fichier, extrait à l'import (les objets y renvoient par « pptx-media:N »).
struct PptxMedia {
    QString zipPath;
    QString kind;             // image | video
    QString fileName;
};

struct PptxSlide {
    int number = 0;
    QString title;
    bool hidden = false;      // masquée dans PowerPoint
    QString notes;
    QJsonObject content;      // diapositive Lyne : layout, background, objects, transition
};

struct PptxAnalysis {
    bool ok = false;
    QString error;
    QString path;
    QString fileName;
    QString title;            // titre du document, sinon nom du fichier
    QString sha256;
    QSizeF slideSizeInches;
    QString aspectLabel;      // « 16:9 », « 4:3 »…
    QList<PptxSlide> slides;
    QList<PptxMedia> media;
    QList<PptxReportLine> report;

    int count(const QString &outcome) const;
    QVariantMap toVariant() const;   // pour l'interface
};

// Lecture d'un fichier PowerPoint (.pptx, PresentationML) : rien n'est écrit, le fichier n'est
// jamais modifié. Sûr à appeler hors du fil principal.
class PptxReader
{
public:
    // `installedFonts` : polices présentes sur ce poste, pour signaler celles qui seront remplacées.
    static PptxAnalysis analyze(const QString &path, const QStringList &installedFonts = {});
    // Contenu d'une partie du fichier (média, XML) ; vide si absente.
    static QByteArray part(const QString &path, const QString &zipPath);

    static constexpr const char *kMediaPrefix = "pptx-media:";
};

} // namespace lyne
