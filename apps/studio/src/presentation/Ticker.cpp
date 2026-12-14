#include "presentation/Ticker.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lyne::Ticker {

namespace {

double cycleLength(const QList<double> &widths, double gap)
{
    double length = 0;
    for (double width : widths)
        length += std::max(0.0, width) + gap;
    return length;
}

// Les messages d'un train parti à `origin`, visibles à `distance` ; ceux qui partiraient à partir de `until`
// appartiennent au train suivant.
void addTrain(QList<Piece> *out, double distance, double screenWidth, double gap, const QList<double> &widths,
              double origin, double until, int seqBase, int epoch)
{
    const qsizetype count = widths.size();
    const double length = cycleLength(widths, gap);
    if (count == 0 || length <= 0)
        return;
    const double widest = *std::max_element(widths.cbegin(), widths.cend());
    // Départ d'un message (en distance) : origin + cycle × length + décalage dans le cycle ;
    // à l'écran : x = screenWidth + départ − distance. Visible si x < screenWidth et x + largeur > 0.
    const long long firstCycle = std::max(0LL, (long long)std::floor((distance - screenWidth - widest - origin) / length));
    const long long lastCycle = (long long)std::floor((distance - origin) / length);
    for (long long cycle = firstCycle; cycle <= lastCycle; ++cycle) {
        double offset = 0;
        for (qsizetype i = 0; i < count; ++i) {
            const double width = std::max(0.0, widths.at(i));
            const double start = origin + double(cycle) * length + offset;
            offset += width + gap;
            if (start >= until)
                return;
            const double x = screenWidth + start - distance;
            if (x < screenWidth && x + width > 0)
                out->append({ seqBase + int(cycle * count + i), int(i), epoch, x, width });
        }
    }
}

} // namespace

double switchOrigin(double switchAt, const QList<double> &previousWidths, double gap)
{
    const double length = cycleLength(previousWidths, gap);
    if (length <= 0 || switchAt <= 0)
        return std::max(0.0, switchAt);
    return std::ceil(switchAt / length) * length;
}

QList<Piece> pieces(double distance, double screenWidth, double gap, const QList<double> &widths,
                    const QList<double> &previousWidths, double switchAt)
{
    QList<Piece> out;
    if (previousWidths.isEmpty() || switchAt < 0) {
        addTrain(&out, distance, screenWidth, gap, widths, 0, std::numeric_limits<double>::infinity(), 0, 0);
        return out;
    }
    const double origin = switchOrigin(switchAt, previousWidths, gap);
    const double previousLength = cycleLength(previousWidths, gap);
    addTrain(&out, distance, screenWidth, gap, previousWidths, 0, origin, 0, -1);
    const int seqBase = previousLength > 0 ? int(std::llround(origin / previousLength) * previousWidths.size()) : 0;
    addTrain(&out, distance, screenWidth, gap, widths, origin, std::numeric_limits<double>::infinity(), seqBase, 0);
    return out;
}

} // namespace lyne::Ticker
