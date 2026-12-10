// ECDSA P-256 : pas encore d'implémentation pour cette plateforme.
// Tant qu'elle manque, aucune signature n'est acceptée : la télécommande y
// est indisponible plutôt que mal protégée. À écrire avec la bibliothèque
// cryptographique du système (CNG sur Windows).

#include "core/EcdsaP256.h"

namespace lyne::EcdsaP256 {

bool isSupported()
{
    return false;
}

bool isValidPublicKey(const QByteArray &)
{
    return false;
}

bool verify(const QByteArray &, const QByteArray &, const QByteArray &)
{
    return false;
}

KeyPair KeyPair::generate()
{
    return {};
}

QByteArray KeyPair::sign(const QByteArray &) const
{
    return {};
}

} // namespace lyne::EcdsaP256
