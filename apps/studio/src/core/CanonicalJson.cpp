#include "core/CanonicalJson.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QVariant>

#include <algorithm>
#include <cmath>

namespace lyne::CanonicalJson {

namespace {

void writeString(QByteArray &out, const QString &text)
{
    out += '"';
    qsizetype runStart = 0;
    const auto flush = [&](qsizetype end) {
        if (end > runStart)
            out += QStringView(text).mid(runStart, end - runStart).toUtf8();  // un substitut isolé devient U+FFFD
    };
    for (qsizetype i = 0; i < text.size(); ++i) {
        const char16_t c = text.at(i).unicode();
        const char *escape = nullptr;
        char buffer[8];
        switch (c) {
        case u'"': escape = "\\\""; break;
        case u'\\': escape = "\\\\"; break;
        case u'\n': escape = "\\n"; break;
        case u'\r': escape = "\\r"; break;
        case u'\t': escape = "\\t"; break;
        case u'\b': escape = "\\b"; break;
        case u'\f': escape = "\\f"; break;
        default:
            if (c < 0x20) {
                static const char digits[] = "0123456789abcdef";
                buffer[0] = '\\'; buffer[1] = 'u'; buffer[2] = '0'; buffer[3] = '0';
                buffer[4] = digits[(c >> 4) & 0xf]; buffer[5] = digits[c & 0xf]; buffer[6] = '\0';
                escape = buffer;
            }
        }
        if (escape) {
            flush(i);
            out += escape;
            runStart = i + 1;
        }
    }
    flush(text.size());
    out += '"';
}

// Nombre non entier, écrit comme le fait Python (repr d'un float) : la plus
// courte suite de chiffres qui redonne exactement le nombre, en écriture
// décimale ordinaire si l'exposant est compris entre -4 et 15, sinon en
// écriture scientifique avec un exposant d'au moins deux chiffres. Qt, lui,
// passe à l'écriture scientifique dès 0.0001 : on ne peut pas s'en remettre
// à son format « g ».
void writeFraction(QByteArray &out, double number)
{
    // « d.ddde±XX » : les chiffres les plus courts et l'exposant, sans décision de mise en forme.
    const QByteArray scientific = QByteArray::number(std::abs(number), 'e', QLocale::FloatingPointShortest);
    const qsizetype mark = scientific.indexOf('e');
    QByteArray digits = scientific.left(mark);
    digits.replace(".", "");
    const int exponent = scientific.mid(mark + 1).toInt();

    if (number < 0)
        out += '-';
    if (exponent >= -4 && exponent < 16) {
        if (exponent < 0) {
            out += "0.";
            out += QByteArray(-exponent - 1, '0');
            out += digits;
        } else {
            const qsizetype whole = exponent + 1;
            if (digits.size() <= whole) {
                out += digits;
                out += QByteArray(whole - digits.size(), '0');
                out += ".0";
            } else {
                out += digits.left(whole);
                out += '.';
                out += digits.mid(whole);
            }
        }
        return;
    }
    out += digits.left(1);
    if (digits.size() > 1) {
        out += '.';
        out += digits.mid(1);
    }
    out += 'e';
    out += exponent < 0 ? '-' : '+';
    const QByteArray magnitude = QByteArray::number(std::abs(exponent));
    if (magnitude.size() < 2)
        out += '0';
    out += magnitude;
}

void writeNumber(QByteArray &out, const QJsonValue &value)
{
    // Qt garde les entiers tels quels : aucune perte au-delà de 2^53.
    const QVariant variant = value.toVariant();
    if (variant.metaType().id() == QMetaType::LongLong) {
        out += QByteArray::number(variant.toLongLong());
        return;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number)) {
        out += "null";  // JSON n'a ni infini ni NaN (Qt ne les produit d'ailleurs pas)
        return;
    }
    if (number == std::trunc(number)) {
        // Valeur entière : tous ses chiffres, sans exposant ni « .0 » (le serveur y lit un entier).
        if (std::abs(number) < 9.0e18)
            out += QByteArray::number(qint64(number));
        else
            out += QByteArray::number(number, 'f', 0);
        return;
    }
    writeFraction(out, number);
}

void write(QByteArray &out, const QJsonValue &value)
{
    switch (value.type()) {
    case QJsonValue::Null:
    case QJsonValue::Undefined:
        out += "null";
        break;
    case QJsonValue::Bool:
        out += value.toBool() ? "true" : "false";
        break;
    case QJsonValue::Double:
        writeNumber(out, value);
        break;
    case QJsonValue::String:
        writeString(out, value.toString());
        break;
    case QJsonValue::Array: {
        out += '[';
        const QJsonArray array = value.toArray();
        bool first = true;
        for (const QJsonValue &item : array) {
            if (!first)
                out += ',';
            first = false;
            write(out, item);
        }
        out += ']';
        break;
    }
    case QJsonValue::Object: {
        const QJsonObject object = value.toObject();
        // Tri par points de code (comme Python), pas par unités UTF-16 (comme QJsonObject).
        QList<std::pair<QList<uint>, QString>> keys;
        keys.reserve(object.size());
        for (auto it = object.constBegin(); it != object.constEnd(); ++it)
            keys.append({ it.key().toUcs4(), it.key() });
        std::sort(keys.begin(), keys.end(), [](const auto &a, const auto &b) {
            return std::lexicographical_compare(a.first.cbegin(), a.first.cend(), b.first.cbegin(), b.first.cend());
        });
        out += '{';
        bool first = true;
        for (const auto &key : std::as_const(keys)) {
            if (!first)
                out += ',';
            first = false;
            writeString(out, key.second);
            out += ':';
            write(out, object.value(key.second));
        }
        out += '}';
        break;
    }
    }
}

} // namespace

QByteArray serialize(const QJsonValue &value)
{
    QByteArray out;
    write(out, value);
    return out;
}

QString checksum(const QJsonValue &value)
{
    return QString::fromLatin1(QCryptographicHash::hash(serialize(value), QCryptographicHash::Sha256).toHex());
}

} // namespace lyne::CanonicalJson
