#pragma once

#include <QByteArray>

#include <memory>

namespace lyne {

// Signatures ECDSA sur la courbe P-256 avec SHA-256, telles que les produit
// WebCrypto dans le navigateur d'une télécommande.
//
// Le calcul est confié à la bibliothèque cryptographique du système
// (Security.framework sur macOS) : Lyne n'implémente aucune primitive
// cryptographique. Sur une plateforme sans implémentation, isSupported()
// renvoie false et toute vérification échoue : la télécommande y est
// indisponible plutôt que mal protégée.
//
// Formats :
//  - clé publique : point non compressé X9.63, 65 octets (0x04 ‖ X ‖ Y) ;
//  - signature : r ‖ s, 64 octets (IEEE P1363, format de WebCrypto).
namespace EcdsaP256 {

constexpr int kPublicKeySize = 65;
constexpr int kSignatureSize = 64;

bool isSupported();

// Vrai si les octets décrivent un point valide de la courbe.
bool isValidPublicKey(const QByteArray &publicKey);

// Vrai seulement si la signature est celle de ce message par cette clé.
bool verify(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature);

// Conversions entre r ‖ s et l'encodage DER (X9.62) attendu par certains
// systèmes. Renvoient un tableau vide si l'entrée est mal formée.
QByteArray rawToDer(const QByteArray &rawSignature);
QByteArray derToRaw(const QByteArray &derSignature);

// Paire de clés éphémère, gardée en mémoire : sert aux essais, à l'autotest
// et à l'hôte d'essai, qui jouent le rôle d'une télécommande.
class KeyPair
{
public:
    KeyPair() = default;
    static KeyPair generate();

    bool isValid() const { return m_key != nullptr; }
    QByteArray publicKey() const { return m_publicKey; }
    QByteArray sign(const QByteArray &message) const;  // r ‖ s, ou vide en cas d'échec

private:
    std::shared_ptr<void> m_key;
    QByteArray m_publicKey;
};

} // namespace EcdsaP256

} // namespace lyne
