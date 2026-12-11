#include "media/NativeAudioPeaks.h"

#include <QElapsedTimer>

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>

#include <algorithm>
#include <cmath>
#include <vector>

// Lecture par AVAssetReader, tirée tampon par tampon depuis le fil appelant. Le décodeur audio de Qt sur macOS
// lit dans une file de travail à lui, qui peut encore tourner quand on le détruit (plantage constaté) : ici,
// rien ne survit à l'appel.

namespace lyne::native {

std::optional<QList<QPair<qint64, float>>> audioPeaks(const QString &path, int timeoutMs)
{
    constexpr double kRate = 8000.0;   // assez pour un niveau par tranche, bien moins de calcul
    constexpr int kChunk = 80;         // 10 ms à 8 kHz
    QList<QPair<qint64, float>> peaks;
    @autoreleasepool {
        AVURLAsset *asset = [AVURLAsset URLAssetWithURL:[NSURL fileURLWithPath:path.toNSString()] options:nil];
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVAssetTrack *> *tracks = [asset tracksWithMediaType:AVMediaTypeAudio];
#pragma clang diagnostic pop
        if (tracks.count == 0)
            return peaks;
        NSError *error = nil;
        AVAssetReader *reader = [AVAssetReader assetReaderWithAsset:asset error:&error];
        if (!reader)
            return peaks;
        NSDictionary *settings = @{
            AVFormatIDKey: @(kAudioFormatLinearPCM),
            AVLinearPCMBitDepthKey: @32,
            AVLinearPCMIsFloatKey: @YES,
            AVLinearPCMIsBigEndianKey: @NO,
            AVLinearPCMIsNonInterleaved: @NO,
            AVNumberOfChannelsKey: @1,
            AVSampleRateKey: @(kRate),
        };
        AVAssetReaderAudioMixOutput *output = [AVAssetReaderAudioMixOutput assetReaderAudioMixOutputWithAudioTracks:tracks
                                                                                                     audioSettings:settings];
        output.alwaysCopiesSampleData = NO;
        if (![reader canAddOutput:output])
            return peaks;
        [reader addOutput:output];
        if (![reader startReading])
            return peaks;

        QElapsedTimer timer;
        timer.start();
        std::vector<float> samples;
        while (CMSampleBufferRef buffer = [output copyNextSampleBuffer]) {
            const CMTime start = CMSampleBufferGetPresentationTimeStamp(buffer);
            const double startSeconds = CMTIME_IS_NUMERIC(start) ? CMTimeGetSeconds(start) : 0.0;
            if (CMBlockBufferRef block = CMSampleBufferGetDataBuffer(buffer)) {
                const size_t bytes = CMBlockBufferGetDataLength(block);
                samples.resize(bytes / sizeof(float));
                if (!samples.empty()
                    && CMBlockBufferCopyDataBytes(block, 0, samples.size() * sizeof(float), samples.data()) == kCMBlockBufferNoErr) {
                    for (size_t first = 0; first < samples.size(); first += kChunk) {
                        const size_t last = std::min(samples.size(), first + kChunk);
                        float peak = 0;
                        for (size_t i = first; i < last; ++i)
                            peak = std::max(peak, std::abs(samples[i]));
                        const double seconds = startSeconds + double(first) / kRate;
                        peaks.append({ qint64(seconds * 1e6), std::min(peak, 1.0f) });
                    }
                }
            }
            CFRelease(buffer);
            if (timer.elapsed() > timeoutMs) {
                [reader cancelReading];
                break;
            }
        }
        if (reader.status == AVAssetReaderStatusFailed)
            peaks.clear();
    }
    return peaks;
}

} // namespace lyne::native
