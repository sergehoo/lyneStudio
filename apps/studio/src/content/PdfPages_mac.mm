#include "content/PdfPages.h"

#include <CoreGraphics/CoreGraphics.h>
#include <CoreFoundation/CoreFoundation.h>

#include <QFile>

namespace lyne::PdfPages {

bool available()
{
    return true;
}

QList<QImage> render(const QString &pdfPath, int width, QString *error)
{
    QList<QImage> pages;
    const QByteArray encoded = QFile::encodeName(pdfPath);
    CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8 *>(encoded.constData()),
                                                           encoded.size(), false);
    CGPDFDocumentRef document = url ? CGPDFDocumentCreateWithURL(url) : nullptr;
    if (url)
        CFRelease(url);
    if (!document) {
        if (error)
            *error = QStringLiteral("PDF illisible : %1").arg(pdfPath);
        return pages;
    }
    const size_t count = CGPDFDocumentGetNumberOfPages(document);
    CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
    for (size_t index = 1; index <= count; ++index) {
        CGPDFPageRef page = CGPDFDocumentGetPage(document, index);
        if (!page)
            continue;
        const CGRect box = CGPDFPageGetBoxRect(page, kCGPDFCropBox);
        const int rotation = CGPDFPageGetRotationAngle(page);
        const bool turned = rotation % 180 != 0;
        const double pageW = turned ? box.size.height : box.size.width;
        const double pageH = turned ? box.size.width : box.size.height;
        if (pageW <= 0 || pageH <= 0)
            continue;
        const int w = width;
        const int h = qMax(1, int(std::lround(width * pageH / pageW)));
        QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        CGContextRef context = CGBitmapContextCreate(image.bits(), w, h, 8, image.bytesPerLine(), space,
                                                     kCGImageAlphaPremultipliedFirst | kCGBitmapByteOrder32Host);
        if (!context)
            continue;
        CGContextSetInterpolationQuality(context, kCGInterpolationHigh);
        CGContextSetShouldAntialias(context, true);
        // La page entière, à l'échelle de l'image. CGPDFPageGetDrawingTransform redresse une page tournée,
        // mais ne sait que réduire : on le place dans un cadre de la taille de la page, puis on agrandit.
        const double fit = double(w) / pageW;
        CGContextScaleCTM(context, fit, fit);
        CGContextConcatCTM(context, CGPDFPageGetDrawingTransform(page, kCGPDFCropBox, CGRectMake(0, 0, pageW, pageH), 0, true));
        CGContextDrawPDFPage(context, page);
        CGContextRelease(context);
        pages << image.convertToFormat(QImage::Format_RGB32);
    }
    CGColorSpaceRelease(space);
    CGPDFDocumentRelease(document);
    if (pages.isEmpty() && error)
        *error = QStringLiteral("Aucune page n'a pu être rendue.");
    return pages;
}

} // namespace lyne::PdfPages
