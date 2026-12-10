#include "media/NativeMediaInspector.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <VideoToolbox/VideoToolbox.h>

namespace lyne::native {

namespace {

QString fourCC(FourCharCode code)
{
    const char chars[5] = { char((code >> 24) & 0xFF), char((code >> 16) & 0xFF), char((code >> 8) & 0xFF),
                            char(code & 0xFF), 0 };
    return QString::fromLatin1(chars).trimmed();
}

QString videoCodecName(FourCharCode code)
{
    switch (code) {
    case kCMVideoCodecType_H264:
        return QStringLiteral("H.264");
    case kCMVideoCodecType_HEVC:
    case 'hev1':
        return QStringLiteral("HEVC (H.265)");
    case kCMVideoCodecType_AppleProRes422:
        return QStringLiteral("Apple ProRes 422");
    case kCMVideoCodecType_AppleProRes422HQ:
        return QStringLiteral("Apple ProRes 422 HQ");
    case kCMVideoCodecType_AppleProRes422LT:
        return QStringLiteral("Apple ProRes 422 LT");
    case kCMVideoCodecType_AppleProRes422Proxy:
        return QStringLiteral("Apple ProRes 422 Proxy");
    case kCMVideoCodecType_AppleProRes4444:
        return QStringLiteral("Apple ProRes 4444");
    case kCMVideoCodecType_MPEG4Video:
        return QStringLiteral("MPEG-4 Part 2");
    case kCMVideoCodecType_MPEG2Video:
        return QStringLiteral("MPEG-2");
    case kCMVideoCodecType_MPEG1Video:
        return QStringLiteral("MPEG-1");
    case kCMVideoCodecType_JPEG:
        return QStringLiteral("Motion JPEG");
    case kCMVideoCodecType_VP9:
        return QStringLiteral("VP9");
    case kCMVideoCodecType_AV1:
        return QStringLiteral("AV1");
    default:
        return {};
    }
}

QString audioCodecName(FourCharCode code)
{
    switch (code) {
    case kAudioFormatMPEG4AAC:
    case kAudioFormatMPEG4AAC_HE:
    case kAudioFormatMPEG4AAC_LD:
        return QStringLiteral("AAC");
    case kAudioFormatMPEGLayer3:
        return QStringLiteral("MP3");
    case kAudioFormatMPEGLayer2:
        return QStringLiteral("MPEG Layer II");
    case kAudioFormatLinearPCM:
        return QStringLiteral("PCM");
    case kAudioFormatAppleLossless:
        return QStringLiteral("Apple Lossless");
    case kAudioFormatAC3:
        return QStringLiteral("AC-3");
    case kAudioFormatEnhancedAC3:
        return QStringLiteral("E-AC-3");
    case kAudioFormatOpus:
        return QStringLiteral("Opus");
    case kAudioFormatFLAC:
        return QStringLiteral("FLAC");
    default:
        return {};
    }
}

QString labelled(const QString &name, FourCharCode code)
{
    const QString tag = fourCC(code);
    return name.isEmpty() ? QStringLiteral("codec « %1 »").arg(tag) : QStringLiteral("%1 (%2)").arg(name, tag);
}

} // namespace

MediaFileInfo inspectMediaFile(const QString &path)
{
    MediaFileInfo info;
    info.available = true;

    @autoreleasepool {
        NSURL *url = [NSURL fileURLWithPath:path.toNSString()];
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:nil];

        // Les accès synchrones sont marqués obsolètes au profit de variantes
        // asynchrones ; pour un fichier local inspecté à l'import, la lecture
        // directe reste la plus simple et ne bloque que brièvement.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        AVAssetTrack *video = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
        if (video) {
            info.frameRate = video.nominalFrameRate;
            if (video.formatDescriptions.count > 0) {
                CMFormatDescriptionRef description = (__bridge CMFormatDescriptionRef)video.formatDescriptions.firstObject;
                const FourCharCode codec = CMFormatDescriptionGetMediaSubType(description);
                info.videoCodec = labelled(videoCodecName(codec), codec);
                info.hardwareDecode = VTIsHardwareDecodeSupported(codec) ? 1 : 0;
            }
        }

        AVAssetTrack *audio = [asset tracksWithMediaType:AVMediaTypeAudio].firstObject;
        if (audio && audio.formatDescriptions.count > 0) {
            CMAudioFormatDescriptionRef description = (__bridge CMAudioFormatDescriptionRef)audio.formatDescriptions.firstObject;
            const FourCharCode codec = CMFormatDescriptionGetMediaSubType(description);
            info.audioCodec = labelled(audioCodecName(codec), codec);
            if (const AudioStreamBasicDescription *basic = CMAudioFormatDescriptionGetStreamBasicDescription(description)) {
                info.audioSampleRate = int(basic->mSampleRate);
                info.audioChannels = int(basic->mChannelsPerFrame);
            }
        }
#pragma clang diagnostic pop
    }

    return info;
}

QImage posterFrame(const QString &path, int maxWidth)
{
    @autoreleasepool {
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:path.toNSString()] options:nil];
        if (!asset)
            return {};
        AVAssetImageGenerator *generator = [AVAssetImageGenerator assetImageGeneratorWithAsset:asset];
        generator.appliesPreferredTrackTransform = YES;   // une vidéo tournée (téléphone) est montrée à l'endroit
        generator.maximumSize = CGSizeMake(maxWidth, maxWidth);
        const Float64 seconds = CMTimeGetSeconds(asset.duration);
        const Float64 at = !(seconds > 0) ? 0.0 : (seconds > 4.0 ? 1.0 : seconds / 4.0);

        __block CGImageRef picture = nullptr;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [generator generateCGImageAsynchronouslyForTime:CMTimeMakeWithSeconds(at, 600)
                                      completionHandler:^(CGImageRef image, CMTime, NSError *) {
            if (image)
                picture = CGImageRetain(image);
            dispatch_semaphore_signal(done);
        }];
        if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 8 * NSEC_PER_SEC)) != 0) {
            [generator cancelAllCGImageGeneration];
            return {};
        }
        if (!picture)
            return {};

        const size_t width = CGImageGetWidth(picture);
        const size_t height = CGImageGetHeight(picture);
        QImage image(int(width), int(height), QImage::Format_RGBA8888_Premultiplied);
        image.fill(Qt::black);
        CGColorSpaceRef space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        CGContextRef context = CGBitmapContextCreate(image.bits(), width, height, 8, size_t(image.bytesPerLine()), space,
                                                     kCGImageAlphaPremultipliedLast | kCGBitmapByteOrder32Big);
        if (context)
            CGContextDrawImage(context, CGRectMake(0, 0, width, height), picture);
        const bool drawn = context != nullptr;
        if (context)
            CGContextRelease(context);
        CGColorSpaceRelease(space);
        CGImageRelease(picture);
        return drawn ? image : QImage();
    }
}

} // namespace lyne::native
