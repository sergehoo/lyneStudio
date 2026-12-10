#pragma once

#include <QImage>
#include <QQuickAsyncImageProvider>
#include <QString>
#include <QThreadPool>

namespace lyne {

// Vignettes des vidéos : une vraie image du fichier, pour que les aperçus de la
// régie (Édition, SUIVANT, bibliothèque) montrent ce que montrera l'antenne.
//
//     Image { source: "image://poster/" + encodeURIComponent(adresseDuFichier) }
//
// L'image est tirée du fichier par le système, hors du fil de l'interface, puis
// gardée dans un dossier de vignettes à côté de la bibliothèque : elle n'est
// refaite que si le fichier change. Si le système ne sait pas en tirer une,
// rien n'est inventé : l'interface garde son repère sans image.
class MediaPosterProvider : public QQuickAsyncImageProvider
{
public:
    explicit MediaPosterProvider(const QString &cacheDirectory);

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    // Chemin local désigné par l'identifiant d'une demande (adresse file:// ou chemin, encodés).
    static QString pathFromId(const QString &id);
    // Fichier de vignette d'une vidéo dans `cacheDirectory` : change avec le fichier (taille, date).
    static QString cacheFileFor(const QString &filePath, const QString &cacheDirectory);
    // Vignette prise dans le dossier, sinon fabriquée puis rangée. Appelable de n'importe quel fil.
    static QImage posterFor(const QString &filePath, const QString &cacheDirectory);

    static constexpr int kPosterWidth = 640;

private:
    QString m_cacheDirectory;
    QThreadPool m_pool;
};

} // namespace lyne
