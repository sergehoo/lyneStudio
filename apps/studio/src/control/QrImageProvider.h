#pragma once

#include "core/QrCode.h"

#include <QQuickImageProvider>
#include <QUrl>

namespace lyne {

// Fournit à l'interface le QR code d'un texte :
//     Image { source: "image://qr/" + encodeURIComponent(texte) }
// Le code est calculé sur le poste ; rien n'est envoyé à l'extérieur.
class QrImageProvider : public QQuickImageProvider
{
public:
    QrImageProvider()
        : QQuickImageProvider(QQuickImageProvider::Image)
    {
    }

    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override
    {
        const QrCode code = QrCode::encode(QUrl::fromPercentEncoding(id.toUtf8()));
        if (!code.isValid())
            return {};
        // Modules en pixels entiers : un QR code agrandi par interpolation se lit mal.
        const int wanted = requestedSize.width() > 0 ? requestedSize.width() : 320;
        const QImage image = code.toImage(qMax(2, wanted / (code.size() + 8)));
        if (size)
            *size = image.size();
        return image;
    }
};

} // namespace lyne
