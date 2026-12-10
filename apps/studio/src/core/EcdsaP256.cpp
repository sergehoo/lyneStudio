#include "core/EcdsaP256.h"

// Partie commune à toutes les plateformes : conversions de format des
// signatures. Aucune primitive cryptographique ici.

namespace lyne::EcdsaP256 {

namespace {

// Entier DER positif à partir de 32 octets gros-boutistes.
QByteArray derInteger(QByteArray value)
{
    while (value.size() > 1 && value.at(0) == 0)
        value.remove(0, 1);
    if (quint8(value.at(0)) & 0x80)
        value.prepend('\0');  // le bit de poids fort marquerait un nombre négatif
    QByteArray encoded;
    encoded.append('\x02');
    encoded.append(char(value.size()));
    encoded.append(value);
    return encoded;
}

// Lit un entier DER à la position donnée et le rend sur 32 octets.
bool readInteger(const QByteArray &der, qsizetype *position, QByteArray *out)
{
    if (*position + 2 > der.size() || der.at(*position) != 0x02)
        return false;
    const int length = quint8(der.at(*position + 1));
    *position += 2;
    if (length < 1 || length > 33 || *position + length > der.size())
        return false;
    QByteArray value = der.mid(*position, length);
    *position += length;
    if (quint8(value.at(0)) & 0x80)
        return false;  // négatif : jamais valide pour r ou s
    while (value.size() > 32 && value.at(0) == 0)
        value.remove(0, 1);
    if (value.size() > 32)
        return false;
    *out = QByteArray(32 - value.size(), '\0') + value;
    return true;
}

} // namespace

QByteArray rawToDer(const QByteArray &rawSignature)
{
    if (rawSignature.size() != kSignatureSize)
        return {};
    const QByteArray body = derInteger(rawSignature.left(32)) + derInteger(rawSignature.mid(32));
    QByteArray der;
    der.append('\x30');
    der.append(char(body.size()));  // au plus 70 octets : longueur sur un seul octet
    der.append(body);
    return der;
}

QByteArray derToRaw(const QByteArray &derSignature)
{
    if (derSignature.size() < 8 || derSignature.size() > 72 || derSignature.at(0) != 0x30)
        return {};
    if (quint8(derSignature.at(1)) != derSignature.size() - 2)
        return {};
    qsizetype position = 2;
    QByteArray r;
    QByteArray s;
    if (!readInteger(derSignature, &position, &r) || !readInteger(derSignature, &position, &s) || position != derSignature.size())
        return {};
    return r + s;
}

} // namespace lyne::EcdsaP256
