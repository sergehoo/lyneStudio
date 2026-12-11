#include "content/PdfPages.h"

namespace lyne::PdfPages {

bool available()
{
    return false;
}

QList<QImage> render(const QString &, int, QString *error)
{
    if (error)
        *error = QStringLiteral("Le rendu des pages PDF n'est pas encore écrit pour ce système.");
    return {};
}

} // namespace lyne::PdfPages
