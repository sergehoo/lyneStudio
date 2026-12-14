#pragma once

#include <QImage>
#include <QList>
#include <QQuickImageProvider>
#include <QString>

namespace lyne {

// Fonds de diapositive fournis par Lyne : dessinés par l'application elle-même (dégradés, lumières, motifs), sans
// fichier téléchargé ni image d'autrui. Le même identifiant donne toujours la même image, à toute taille.
struct BackgroundTemplate {
    QString id;
    QString name;
    QString category;   // « Dégradés », « Lumière », « Géométrie », « Clairs »
    bool light = false; // fond clair : texte sombre conseillé
};

const QList<BackgroundTemplate> &backgroundTemplates();
const BackgroundTemplate *backgroundTemplate(const QString &id);
// L'image du fond à la taille voulue ; vide si l'identifiant est inconnu.
QImage renderBackground(const QString &id, const QSize &size);

// image://lynebg/<id> : vignettes de la galerie, dessinées à la taille demandée.
class BackgroundTemplateProvider : public QQuickImageProvider
{
public:
    BackgroundTemplateProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
};

} // namespace lyne
