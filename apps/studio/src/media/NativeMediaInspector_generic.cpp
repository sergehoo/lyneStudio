#include "media/NativeMediaInspector.h"

// Pas d'inspection native ici (Windows, Linux) : à écrire avec Media
// Foundation ou à remplacer par le backend FFmpeg de Qt, qui fournit ces
// informations. D'ici là, le codec est annoncé « non identifié ».

namespace lyne::native {

MediaFileInfo inspectMediaFile(const QString &)
{
    return {};
}

QImage posterFrame(const QString &, int)
{
    return {};   // pas d'extraction native ici : la vignette reste un repère sans image
}

} // namespace lyne::native
