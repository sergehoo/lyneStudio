// ECDSA P-256 par Security.framework (macOS).

#include "core/EcdsaP256.h"

#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace lyne::EcdsaP256 {

namespace {

SecKeyRef createPublicKey(const QByteArray &publicKey)
{
    if (publicKey.size() != kPublicKeySize || publicKey.at(0) != 0x04)
        return nullptr;
    NSDictionary *attributes = @{
        (__bridge id)kSecAttrKeyType : (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
        (__bridge id)kSecAttrKeyClass : (__bridge id)kSecAttrKeyClassPublic,
        (__bridge id)kSecAttrKeySizeInBits : @256,
    };
    NSData *data = [NSData dataWithBytes:publicKey.constData() length:NSUInteger(publicKey.size())];
    CFErrorRef error = nullptr;
    // Le système refuse un point qui n'est pas sur la courbe.
    SecKeyRef key = SecKeyCreateWithData((__bridge CFDataRef)data, (__bridge CFDictionaryRef)attributes, &error);
    if (error)
        CFRelease(error);
    return key;
}

} // namespace

bool isSupported()
{
    return true;
}

bool isValidPublicKey(const QByteArray &publicKey)
{
    SecKeyRef key = createPublicKey(publicKey);
    if (!key)
        return false;
    CFRelease(key);
    return true;
}

bool verify(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature)
{
    const QByteArray der = rawToDer(signature);
    if (der.isEmpty())
        return false;
    SecKeyRef key = createPublicKey(publicKey);
    if (!key)
        return false;

    NSData *messageData = [NSData dataWithBytes:message.constData() length:NSUInteger(message.size())];
    NSData *signatureData = [NSData dataWithBytes:der.constData() length:NSUInteger(der.size())];
    CFErrorRef error = nullptr;
    const bool valid = SecKeyVerifySignature(key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                             (__bridge CFDataRef)messageData, (__bridge CFDataRef)signatureData, &error);
    if (error)
        CFRelease(error);
    CFRelease(key);
    return valid;
}

KeyPair KeyPair::generate()
{
    KeyPair pair;
    NSDictionary *attributes = @{
        (__bridge id)kSecAttrKeyType : (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
        (__bridge id)kSecAttrKeySizeInBits : @256,
        // Clé en mémoire seulement : rien n'est écrit dans le trousseau.
        (__bridge id)kSecPrivateKeyAttrs : @{ (__bridge id)kSecAttrIsPermanent : @NO },
    };
    CFErrorRef error = nullptr;
    SecKeyRef privateKey = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attributes, &error);
    if (error)
        CFRelease(error);
    if (!privateKey)
        return pair;

    SecKeyRef publicKey = SecKeyCopyPublicKey(privateKey);
    CFDataRef exported = publicKey ? SecKeyCopyExternalRepresentation(publicKey, nullptr) : nullptr;
    if (publicKey)
        CFRelease(publicKey);
    if (!exported || CFDataGetLength(exported) != kPublicKeySize) {
        if (exported)
            CFRelease(exported);
        CFRelease(privateKey);
        return pair;
    }
    pair.m_publicKey = QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(exported)), int(CFDataGetLength(exported)));
    CFRelease(exported);
    pair.m_key = std::shared_ptr<void>(const_cast<void *>(static_cast<const void *>(privateKey)),
                                       [](void *key) { CFRelease(static_cast<SecKeyRef>(key)); });
    return pair;
}

QByteArray KeyPair::sign(const QByteArray &message) const
{
    if (!m_key)
        return {};
    NSData *messageData = [NSData dataWithBytes:message.constData() length:NSUInteger(message.size())];
    CFErrorRef error = nullptr;
    CFDataRef der = SecKeyCreateSignature(static_cast<SecKeyRef>(m_key.get()), kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                          (__bridge CFDataRef)messageData, &error);
    if (error)
        CFRelease(error);
    if (!der)
        return {};
    const QByteArray raw = derToRaw(QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(der)), int(CFDataGetLength(der))));
    CFRelease(der);
    return raw;
}

} // namespace lyne::EcdsaP256
