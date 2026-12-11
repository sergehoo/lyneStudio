#include "media/NativeAudioPeaks.h"

// Pas de lecteur natif ici (Windows, Linux) : le décodeur de Qt prend le relais.

namespace lyne::native {

std::optional<QList<QPair<qint64, float>>> audioPeaks(const QString &, int)
{
    return std::nullopt;
}

} // namespace lyne::native
