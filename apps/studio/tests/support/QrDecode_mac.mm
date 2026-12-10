// Décodage d'un QR code par le système (CoreImage), pour vérifier dans les
// tests que les codes produits par Lyne sont réellement lisibles par un
// décodeur indépendant du nôtre.

#include <QImage>
#include <QString>

#import <CoreImage/CoreImage.h>

QString decodeQrWithSystem(const QImage &image)
{
    @autoreleasepool {
        CGImageRef cgImage = image.toCGImage();
        if (!cgImage)
            return {};
        CIImage *ciImage = [CIImage imageWithCGImage:cgImage];
        CGImageRelease(cgImage);

        CIDetector *detector = [CIDetector detectorOfType:CIDetectorTypeQRCode
                                                  context:nil
                                                  options:@{ CIDetectorAccuracy : CIDetectorAccuracyHigh }];
        for (CIFeature *feature in [detector featuresInImage:ciImage]) {
            if ([feature isKindOfClass:[CIQRCodeFeature class]]) {
                NSString *message = ((CIQRCodeFeature *)feature).messageString;
                if (message)
                    return QString::fromNSString(message);
            }
        }
    }
    return {};
}
