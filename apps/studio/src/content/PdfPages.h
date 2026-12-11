#pragma once

#include <QImage>
#include <QList>
#include <QString>

namespace lyne {

// Pages d'un document PDF rendues en images (import aplati d'une présentation). Sur macOS, rendu
// natif (CoreGraphics) ; ailleurs, indisponible, et dit comme tel.
namespace PdfPages {

bool available();
// Chaque page, à `width` pixels de large (proportions gardées). Liste vide et `error` en cas d'échec.
QList<QImage> render(const QString &pdfPath, int width, QString *error);

} // namespace PdfPages

// LibreOffice, s'il est installé : il dessine les diapositives d'un .pptx dans un PDF, sans interface.
namespace OfficeRenderer {

// Chemin de soffice (variable LYNE_SOFFICE, PATH, emplacement habituel) ; vide s'il est absent.
QString soffice();
// Convertit `file` en PDF dans `outputDir` ; renvoie le chemin du PDF, ou vide et `error`.
QString toPdf(const QString &file, const QString &outputDir, int timeoutMs, QString *error);

} // namespace OfficeRenderer

} // namespace lyne
