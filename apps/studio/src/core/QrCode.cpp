#include "core/QrCode.h"

#include <QPainter>

#include <array>
#include <cstdlib>

namespace lyne {

namespace {

// Niveau de correction M, versions 1 à 9 : codets de correction par bloc,
// puis blocs du groupe 1 (nombre, codets de données) et du groupe 2.
struct VersionInfo {
    int ecPerBlock;
    int blocks1;
    int data1;
    int blocks2;
    int data2;

    int dataCodewords() const { return blocks1 * data1 + blocks2 * data2; }
};

constexpr std::array<VersionInfo, 10> kVersions { {
    { 0, 0, 0, 0, 0 },      // (pas de version 0)
    { 10, 1, 16, 0, 0 },
    { 16, 1, 28, 0, 0 },
    { 26, 1, 44, 0, 0 },
    { 18, 2, 32, 0, 0 },
    { 24, 2, 43, 0, 0 },
    { 16, 4, 27, 0, 0 },
    { 18, 4, 31, 0, 0 },
    { 22, 2, 38, 2, 39 },
    { 22, 3, 36, 2, 37 },
} };

constexpr int kMaxVersion = 9;

// --- Corps de Galois GF(256), polynôme x⁸ + x⁴ + x³ + x² + 1 -------------------

quint8 multiply(quint8 x, quint8 y)
{
    int z = 0;
    for (int i = 7; i >= 0; --i) {
        z = (z << 1) ^ ((z >> 7) * 0x11D);
        z ^= ((y >> i) & 1) * x;
    }
    return quint8(z);
}

QList<quint8> generatorPolynomial(int degree)
{
    QList<quint8> result(degree, 0);
    result[degree - 1] = 1;
    quint8 root = 1;
    for (int i = 0; i < degree; ++i) {
        for (int j = 0; j < degree; ++j) {
            result[j] = multiply(result[j], root);
            if (j + 1 < degree)
                result[j] ^= result[j + 1];
        }
        root = multiply(root, 2);
    }
    return result;
}

QList<quint8> errorCorrection(const QList<quint8> &data, const QList<quint8> &divisor)
{
    QList<quint8> result(divisor.size(), 0);
    for (const quint8 byte : data) {
        const quint8 factor = byte ^ result.takeFirst();
        result.append(0);
        for (int i = 0; i < result.size(); ++i)
            result[i] ^= multiply(divisor.at(i), factor);
    }
    return result;
}

// --- Matrice ----------------------------------------------------------------------

struct Matrix {
    int size = 0;
    QList<bool> modules;
    QList<bool> reserved;  // modules de fonction, hors données et hors masque

    explicit Matrix(int side)
        : size(side)
        , modules(side * side, false)
        , reserved(side * side, false)
    {
    }

    bool inside(int x, int y) const { return x >= 0 && x < size && y >= 0 && y < size; }
    bool at(int x, int y) const { return modules.at(y * size + x); }
    bool isReserved(int x, int y) const { return reserved.at(y * size + x); }

    void setFunction(int x, int y, bool dark)
    {
        modules[y * size + x] = dark;
        reserved[y * size + x] = true;
    }
};

void drawFinder(Matrix &matrix, int cx, int cy)
{
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const int distance = qMax(std::abs(dx), std::abs(dy));
            if (matrix.inside(cx + dx, cy + dy))
                matrix.setFunction(cx + dx, cy + dy, distance != 2 && distance != 4);
        }
    }
}

void drawAlignment(Matrix &matrix, int cx, int cy)
{
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx)
            matrix.setFunction(cx + dx, cy + dy, qMax(std::abs(dx), std::abs(dy)) != 1);
    }
}

QList<int> alignmentPositions(int version, int size)
{
    if (version == 1)
        return {};
    const int count = version / 7 + 2;
    const int step = (version * 4 + count * 2 + 1) / (count * 2 - 2) * 2;
    QList<int> positions(count, 6);
    for (int i = count - 1, position = size - 7; i >= 1; --i, position -= step)
        positions[i] = position;
    return positions;
}

void drawFormat(Matrix &matrix, int mask)
{
    // Niveau M : bits 00. Code BCH(15,5), puis masque fixe 0x5412.
    const int data = (0 << 3) | mask;
    int remainder = data;
    for (int i = 0; i < 10; ++i)
        remainder = (remainder << 1) ^ ((remainder >> 9) * 0x537);
    const int bits = ((data << 10) | remainder) ^ 0x5412;
    const auto bit = [bits](int i) { return ((bits >> i) & 1) != 0; };
    const int size = matrix.size;

    for (int i = 0; i <= 5; ++i)
        matrix.setFunction(8, i, bit(i));
    matrix.setFunction(8, 7, bit(6));
    matrix.setFunction(8, 8, bit(7));
    matrix.setFunction(7, 8, bit(8));
    for (int i = 9; i < 15; ++i)
        matrix.setFunction(14 - i, 8, bit(i));

    for (int i = 0; i < 8; ++i)
        matrix.setFunction(size - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i)
        matrix.setFunction(8, size - 15 + i, bit(i));
    matrix.setFunction(8, size - 8, true);  // module toujours sombre
}

void drawVersion(Matrix &matrix, int version)
{
    if (version < 7)
        return;
    int remainder = version;
    for (int i = 0; i < 12; ++i)
        remainder = (remainder << 1) ^ ((remainder >> 11) * 0x1F25);
    const int bits = (version << 12) | remainder;
    for (int i = 0; i < 18; ++i) {
        const bool dark = ((bits >> i) & 1) != 0;
        const int a = matrix.size - 11 + i % 3;
        const int b = i / 3;
        matrix.setFunction(a, b, dark);
        matrix.setFunction(b, a, dark);
    }
}

void drawFunctionPatterns(Matrix &matrix, int version)
{
    const int size = matrix.size;
    for (int i = 0; i < size; ++i) {
        matrix.setFunction(6, i, i % 2 == 0);
        matrix.setFunction(i, 6, i % 2 == 0);
    }
    drawFinder(matrix, 3, 3);
    drawFinder(matrix, size - 4, 3);
    drawFinder(matrix, 3, size - 4);

    const QList<int> positions = alignmentPositions(version, size);
    const int count = int(positions.size());
    for (int i = 0; i < count; ++i) {
        for (int j = 0; j < count; ++j) {
            // Les trois coins portent déjà un motif de repérage.
            if ((i == 0 && j == 0) || (i == 0 && j == count - 1) || (i == count - 1 && j == 0))
                continue;
            drawAlignment(matrix, positions.at(i), positions.at(j));
        }
    }

    drawFormat(matrix, 0);  // réserve l'emplacement ; la vraie valeur vient avec le masque retenu
    drawVersion(matrix, version);
}

void drawCodewords(Matrix &matrix, const QList<quint8> &codewords)
{
    const int size = matrix.size;
    const int totalBits = int(codewords.size()) * 8;
    int index = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;  // la colonne de synchronisation est sautée
        for (int vertical = 0; vertical < size; ++vertical) {
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool upward = ((right + 1) & 2) == 0;
                const int y = upward ? size - 1 - vertical : vertical;
                if (!matrix.isReserved(x, y) && index < totalBits) {
                    matrix.modules[y * size + x] = ((codewords.at(index >> 3) >> (7 - (index & 7))) & 1) != 0;
                    ++index;
                }
            }
        }
    }
}

bool maskBit(int mask, int x, int y)
{
    switch (mask) {
    case 0:
        return (x + y) % 2 == 0;
    case 1:
        return y % 2 == 0;
    case 2:
        return x % 3 == 0;
    case 3:
        return (x + y) % 3 == 0;
    case 4:
        return (x / 3 + y / 2) % 2 == 0;
    case 5:
        return x * y % 2 + x * y % 3 == 0;
    case 6:
        return (x * y % 2 + x * y % 3) % 2 == 0;
    default:
        return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

void applyMask(Matrix &matrix, int mask)
{
    for (int y = 0; y < matrix.size; ++y) {
        for (int x = 0; x < matrix.size; ++x) {
            if (!matrix.isReserved(x, y) && maskBit(mask, x, y))
                matrix.modules[y * matrix.size + x] = !matrix.modules.at(y * matrix.size + x);
        }
    }
}

// Pénalité d'un masque : séries, blocs, faux motifs de repérage, déséquilibre.
int penalty(const Matrix &matrix)
{
    const int size = matrix.size;
    int result = 0;

    // Motif 1:1:3:1:1 bordé de quatre modules clairs, dans un sens ou dans l'autre.
    static constexpr std::array<bool, 11> kPatternA { true, false, true, true, true, false, true, false, false, false, false };
    static constexpr std::array<bool, 11> kPatternB { false, false, false, false, true, false, true, true, true, false, true };

    for (int pass = 0; pass < 2; ++pass) {
        const auto cell = [&](int line, int position) {
            return pass == 0 ? matrix.at(position, line) : matrix.at(line, position);
        };
        for (int line = 0; line < size; ++line) {
            int run = 1;
            for (int position = 1; position <= size; ++position) {
                if (position < size && cell(line, position) == cell(line, position - 1)) {
                    ++run;
                } else {
                    if (run >= 5)
                        result += 3 + (run - 5);
                    run = 1;
                }
            }
            for (int position = 0; position + 11 <= size; ++position) {
                bool matchA = true;
                bool matchB = true;
                for (int k = 0; k < 11; ++k) {
                    const bool dark = cell(line, position + k);
                    matchA = matchA && dark == kPatternA[k];
                    matchB = matchB && dark == kPatternB[k];
                }
                if (matchA || matchB)
                    result += 40;
            }
        }
    }

    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            const bool color = matrix.at(x, y);
            if (color == matrix.at(x + 1, y) && color == matrix.at(x, y + 1) && color == matrix.at(x + 1, y + 1))
                result += 3;
        }
    }

    int dark = 0;
    for (const bool module : matrix.modules)
        dark += module ? 1 : 0;
    const int total = size * size;
    const int deviation = (std::abs(dark * 20 - total * 10) + total - 1) / total - 1;
    result += qMax(0, deviation) * 10;

    return result;
}

} // namespace

QrCode QrCode::encode(const QByteArray &data)
{
    QrCode code;

    // Plus petite version capable de porter : mode (4 bits), longueur (8 bits), données.
    int version = 0;
    for (int candidate = 1; candidate <= kMaxVersion; ++candidate) {
        if (4 + 8 + data.size() * 8 <= kVersions[candidate].dataCodewords() * 8) {
            version = candidate;
            break;
        }
    }
    if (version == 0 || data.size() > 255)
        return code;

    const VersionInfo &info = kVersions[version];
    const int capacityBits = info.dataCodewords() * 8;

    // --- Flux de bits -----------------------------------------------------------
    QList<bool> bits;
    const auto append = [&bits](int value, int count) {
        for (int i = count - 1; i >= 0; --i)
            bits.append(((value >> i) & 1) != 0);
    };
    append(0b0100, 4);            // mode octets
    append(int(data.size()), 8);  // longueur sur 8 bits pour les versions 1 à 9
    for (const char byte : data)
        append(quint8(byte), 8);
    append(0, qMin(4, capacityBits - int(bits.size())));  // terminateur
    append(0, (8 - int(bits.size()) % 8) % 8);             // alignement sur l'octet
    for (int pad = 0xEC; bits.size() < capacityBits; pad ^= 0xEC ^ 0x11)
        append(pad, 8);

    QList<quint8> dataCodewords(bits.size() / 8, 0);
    for (int i = 0; i < bits.size(); ++i)
        dataCodewords[i >> 3] |= quint8(bits.at(i) ? 1 << (7 - (i & 7)) : 0);

    // --- Blocs et correction d'erreur ---------------------------------------------
    const QList<quint8> divisor = generatorPolynomial(info.ecPerBlock);
    QList<QList<quint8>> dataBlocks;
    QList<QList<quint8>> ecBlocks;
    int offset = 0;
    for (int group = 0; group < 2; ++group) {
        const int count = group == 0 ? info.blocks1 : info.blocks2;
        const int length = group == 0 ? info.data1 : info.data2;
        for (int i = 0; i < count; ++i) {
            const QList<quint8> block = dataCodewords.mid(offset, length);
            offset += length;
            dataBlocks.append(block);
            ecBlocks.append(errorCorrection(block, divisor));
        }
    }

    // Entrelacement : un codet de chaque bloc à tour de rôle, données puis correction.
    QList<quint8> codewords;
    const int longest = qMax(info.data1, info.data2);
    for (int i = 0; i < longest; ++i) {
        for (const QList<quint8> &block : std::as_const(dataBlocks)) {
            if (i < block.size())
                codewords.append(block.at(i));
        }
    }
    for (int i = 0; i < info.ecPerBlock; ++i) {
        for (const QList<quint8> &block : std::as_const(ecBlocks))
            codewords.append(block.at(i));
    }

    // --- Matrice : motifs, données, meilleur masque ----------------------------------
    const int size = 17 + 4 * version;
    Matrix matrix(size);
    drawFunctionPatterns(matrix, version);
    drawCodewords(matrix, codewords);

    int bestMask = 0;
    int bestPenalty = -1;
    for (int mask = 0; mask < 8; ++mask) {
        applyMask(matrix, mask);
        drawFormat(matrix, mask);
        const int score = penalty(matrix);
        if (bestPenalty < 0 || score < bestPenalty) {
            bestPenalty = score;
            bestMask = mask;
        }
        applyMask(matrix, mask);  // appliquer deux fois annule le masque
    }
    applyMask(matrix, bestMask);
    drawFormat(matrix, bestMask);

    code.m_version = version;
    code.m_size = size;
    code.m_modules = matrix.modules;
    return code;
}

QImage QrCode::toImage(int pixelsPerModule) const
{
    if (!isValid() || pixelsPerModule < 1)
        return {};
    constexpr int kQuietZone = 4;
    const int side = (m_size + 2 * kQuietZone) * pixelsPerModule;
    QImage image(side, side, QImage::Format_RGB32);
    image.fill(Qt::white);
    QPainter painter(&image);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::black);
    for (int y = 0; y < m_size; ++y) {
        for (int x = 0; x < m_size; ++x) {
            if (module(x, y))
                painter.drawRect((x + kQuietZone) * pixelsPerModule, (y + kQuietZone) * pixelsPerModule,
                                 pixelsPerModule, pixelsPerModule);
        }
    }
    return image;
}

} // namespace lyne
