#pragma once

#include <QImage>
#include <QList>
#include <QPair>
#include <QQuickAsyncImageProvider>
#include <QString>
#include <QThreadPool>
#include <QVector>

namespace lyne {

// Formes d'onde des sons et des vidéos, pour les clips de la timeline :
//
//     Image { source: "image://waveform/" + encodeURIComponent(adresseDuFichier) }
//
// Le son est décodé hors du fil de l'interface (QAudioDecoder) ; chaque colonne de l'image dit le plus fort
// niveau de sa tranche de temps. Un fichier sans son, ou que le décodeur ne sait pas lire, ne donne pas d'image :
// rien n'est inventé, la timeline montre alors le clip sans forme d'onde.
class MediaWaveformProvider : public QQuickAsyncImageProvider
{
public:
    MediaWaveformProvider();

    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

    // Niveaux (0 à 1) du son d'un fichier, en `columns` tranches égales de toute sa durée. Vide si le fichier n'a
    // pas de son lisible. Appelable de n'importe quel fil (il y attend le décodeur, jusqu'à `timeoutMs`).
    static QVector<float> levels(const QString &filePath, int columns, int timeoutMs = 20000);
    // L'image des niveaux, à l'échelle du plus fort d'entre eux.
    static QImage draw(const QVector<float> &levels, const QSize &size, const QColor &color);

private:
    // Hors macOS : le décodeur de Qt, attendu dans le fil appelant. Faux si le fichier est illisible.
    static bool decodeWithQt(const QString &filePath, int timeoutMs, QList<QPair<qint64, float>> *peaks);

    QThreadPool m_pool;
};

}  // namespace lyne
