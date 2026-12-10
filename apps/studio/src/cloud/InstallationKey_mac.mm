// Clé du poste dans le Trousseau macOS (Security.framework).

#include "cloud/InstallationKey.h"

#include "core/EcdsaP256.h"

#include <QCoreApplication>
#include <QFileInfo>

#import <Foundation/Foundation.h>
#import <Security/Security.h>

// Les trousseaux en fichier (SecKeychain*) sont déclarés obsolètes par Apple
// mais restent le seul magasin ouvert à une application non signée par un
// développeur identifié. À revoir quand Lyne Studio sera signé et pourra
// utiliser le trousseau à protection des données.
#pragma clang diagnostic ignored "-Wdeprecated-declarations"

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("InstallationKey", text);
}

QString describe(OSStatus status)
{
    NSString *message = CFBridgingRelease(SecCopyErrorMessageString(status, nullptr));
    return message ? QString::fromNSString(message) : QStringLiteral("erreur %1").arg(int(status));
}

QString describe(CFErrorRef error)
{
    if (!error)
        return {};
    NSError *bridged = CFBridgingRelease(error);
    return QString::fromNSString(bridged.localizedDescription);
}

// Mot de passe du trousseau d'essai : il ne protège rien de réel (clés
// jetables d'essais automatiques), il sert seulement à l'ouvrir sans
// question posée à l'utilisateur.
constexpr const char *kTestKeychainPassword = "lyne-trousseau-d-essai";

class KeychainKeyStore final : public InstallationKeyStore
{
public:
    explicit KeychainKeyStore(SecKeychainRef keychain = nullptr)
        : m_keychain(keychain)
    {
    }

    ~KeychainKeyStore() override
    {
        if (m_keychain)
            CFRelease(m_keychain);
    }

    bool isAvailable() const override { return true; }

    QString description() const override
    {
        return m_keychain ? tr("trousseau d'essai, dans un fichier à part") : tr("Trousseau macOS de la session");
    }

    bool create(const QString &label, QString *error) override
    {
        if (contains(label)) {
            if (error)
                *error = tr("Une clé existe déjà sous cette étiquette.");
            return false;
        }
        NSMutableDictionary *attributes = [@{
            (__bridge id)kSecAttrKeyType : (__bridge id)kSecAttrKeyTypeECSECPrimeRandom,
            (__bridge id)kSecAttrKeySizeInBits : @256,
            // À CE niveau : placé parmi les attributs de la clé privée, il est ignoré sans erreur.
            (__bridge id)kSecAttrIsExtractable : @NO,
            (__bridge id)kSecAttrLabel : @"Lyne Studio — clé du poste",
            (__bridge id)kSecPrivateKeyAttrs : @{
                (__bridge id)kSecAttrIsPermanent : @YES,
                (__bridge id)kSecAttrApplicationTag : tag(label),
            },
        } mutableCopy];
        if (m_keychain)
            attributes[(__bridge id)kSecUseKeychain] = (__bridge id)m_keychain;

        CFErrorRef failure = nullptr;
        SecKeyRef key = SecKeyCreateRandomKey((__bridge CFDictionaryRef)attributes, &failure);
        if (!key) {
            if (error)
                *error = tr("Le Trousseau a refusé de créer la clé : %1").arg(describe(failure));
            else if (failure)
                CFRelease(failure);
            return false;
        }
        CFRelease(key);

        // Contrôle après coup : une clé qui se laisserait exporter n'est pas gardée.
        if (privateKeyIsExportable(label)) {
            remove(label);
            if (error)
                *error = tr("La clé créée restait exportable : elle a été supprimée.");
            return false;
        }
        return true;
    }

    bool contains(const QString &label) const override
    {
        SecKeyRef key = find(label);
        if (!key)
            return false;
        CFRelease(key);
        return true;
    }

    QByteArray publicKey(const QString &label) const override
    {
        SecKeyRef key = find(label);
        if (!key)
            return {};
        SecKeyRef publicPart = SecKeyCopyPublicKey(key);
        CFRelease(key);
        if (!publicPart)
            return {};
        NSData *exported = CFBridgingRelease(SecKeyCopyExternalRepresentation(publicPart, nullptr));
        CFRelease(publicPart);
        if (!exported || exported.length != NSUInteger(EcdsaP256::kPublicKeySize))
            return {};
        return QByteArray(static_cast<const char *>(exported.bytes), int(exported.length));
    }

    QByteArray sign(const QString &label, const QByteArray &message, QString *error) const override
    {
        SecKeyRef key = find(label);
        if (!key) {
            if (error)
                *error = tr("Clé du poste introuvable dans le Trousseau.");
            return {};
        }
        NSData *data = [NSData dataWithBytes:message.constData() length:NSUInteger(message.size())];
        CFErrorRef failure = nullptr;
        NSData *der = CFBridgingRelease(SecKeyCreateSignature(key, kSecKeyAlgorithmECDSASignatureMessageX962SHA256,
                                                              (__bridge CFDataRef)data, &failure));
        CFRelease(key);
        if (!der) {
            if (error)
                *error = tr("Le Trousseau a refusé de signer : %1").arg(describe(failure));
            else if (failure)
                CFRelease(failure);
            return {};
        }
        return EcdsaP256::derToRaw(QByteArray(static_cast<const char *>(der.bytes), int(der.length)));
    }

    bool remove(const QString &label) override
    {
        NSMutableDictionary *query = [@{
            (__bridge id)kSecClass : (__bridge id)kSecClassKey,
            (__bridge id)kSecAttrApplicationTag : tag(label),
        } mutableCopy];
        scope(query);
        bool removed = false;
        // La partie publique peut avoir été rangée à côté : on retire tout ce qui porte cette étiquette.
        for (int i = 0; i < 4; ++i) {
            if (SecItemDelete((__bridge CFDictionaryRef)query) != errSecSuccess)
                break;
            removed = true;
        }
        return removed;
    }

    bool privateKeyIsExportable(const QString &label) const override
    {
        SecKeyRef key = find(label);
        if (!key)
            return false;
        CFErrorRef failure = nullptr;
        CFDataRef exported = SecKeyCopyExternalRepresentation(key, &failure);
        CFRelease(key);
        if (failure)
            CFRelease(failure);
        if (!exported)
            return false;
        CFRelease(exported);
        return true;
    }

private:
    static NSData *tag(const QString &label)
    {
        return [(QStringLiteral("app.lynepresenter.studio.installation.") + label).toNSString() dataUsingEncoding:NSUTF8StringEncoding];
    }

    void scope(NSMutableDictionary *query) const
    {
        if (m_keychain)
            query[(__bridge id)kSecMatchSearchList] = @[ (__bridge id)m_keychain ];
    }

    SecKeyRef find(const QString &label) const
    {
        NSMutableDictionary *query = [@{
            (__bridge id)kSecClass : (__bridge id)kSecClassKey,
            (__bridge id)kSecAttrKeyClass : (__bridge id)kSecAttrKeyClassPrivate,
            (__bridge id)kSecAttrApplicationTag : tag(label),
            (__bridge id)kSecReturnRef : @YES,
        } mutableCopy];
        scope(query);
        CFTypeRef found = nullptr;
        if (SecItemCopyMatching((__bridge CFDictionaryRef)query, &found) != errSecSuccess || !found)
            return nullptr;
        return static_cast<SecKeyRef>(const_cast<void *>(found));
    }

    SecKeychainRef m_keychain = nullptr;
};

} // namespace

std::unique_ptr<InstallationKeyStore> InstallationKeyStore::system()
{
    return std::make_unique<KeychainKeyStore>();
}

std::unique_ptr<InstallationKeyStore> InstallationKeyStore::temporaryKeychain(const QString &filePath, QString *error)
{
    // Un essai automatique ne doit jamais faire apparaître une demande du Trousseau.
    SecKeychainSetUserInteractionAllowed(false);

    const QByteArray path = filePath.toUtf8();
    const UInt32 passwordLength = UInt32(strlen(kTestKeychainPassword));
    SecKeychainRef keychain = nullptr;
    OSStatus status;
    if (QFileInfo::exists(filePath)) {
        status = SecKeychainOpen(path.constData(), &keychain);
        if (status == errSecSuccess)
            status = SecKeychainUnlock(keychain, passwordLength, kTestKeychainPassword, true);
    } else {
        status = SecKeychainCreate(path.constData(), passwordLength, kTestKeychainPassword, false, nullptr, &keychain);
    }
    if (status != errSecSuccess || !keychain) {
        if (keychain)
            CFRelease(keychain);
        if (error)
            *error = tr("Trousseau d'essai inutilisable : %1").arg(describe(status));
        return nullptr;
    }
    return std::make_unique<KeychainKeyStore>(keychain);
}

} // namespace lyne
