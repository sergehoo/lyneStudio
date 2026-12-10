#pragma once

#include <QByteArray>
#include <QJsonValue>
#include <QString>

namespace lyne {

// Forme canonique d'un document JSON, telle que la calcule l'API Lyne Admin
// (Python : json.dumps(sort_keys=True, separators=(",", ":"),
// ensure_ascii=False), encodé en UTF-8) :
//
//  - clés d'objet triées par points de code Unicode, sans espace ;
//  - chaînes en UTF-8, seuls « " », « \ » et les caractères de contrôle
//    (U+0000 à U+001F) sont échappés ;
//  - nombres entiers en chiffres décimaux ; autres nombres dans leur plus
//    courte écriture exacte.
//
// Le texte produit est un point fixe de la forme canonique du serveur : le
// serveur qui le relit puis le réécrit obtient exactement les mêmes octets,
// donc la même empreinte. C'est ce que contrôlent les vecteurs partagés de
// docs/api/canonical-json-vectors.json, lus par les essais des deux côtés.
namespace CanonicalJson {

QByteArray serialize(const QJsonValue &value);

// SHA-256 de la forme canonique, en hexadécimal minuscule.
QString checksum(const QJsonValue &value);

} // namespace CanonicalJson

} // namespace lyne
