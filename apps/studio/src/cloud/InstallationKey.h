#pragma once

#include <QByteArray>
#include <QString>

#include <memory>

namespace lyne {

// Magasin de la clé privée du poste : celle qui signe ses requêtes de
// synchronisation vers Lyne Admin. Le serveur n'en connaît que la clé
// publique.
//
// Sur macOS, la clé est créée dans le Trousseau, non exportable : Lyne ne
// voit jamais ses octets, il demande seulement au système de signer. Sur une
// plateforme sans magasin protégé, isAvailable() renvoie false et la
// synchronisation est indisponible, plutôt qu'adossée à une clé posée en
// clair sur le disque.
class InstallationKeyStore
{
public:
    virtual ~InstallationKeyStore() = default;

    virtual bool isAvailable() const = 0;
    // Où la clé est gardée, en clair pour l'opérateur.
    virtual QString description() const = 0;

    // Crée une paire de clés ECDSA P-256 sous cette étiquette. Échoue si elle existe déjà.
    virtual bool create(const QString &label, QString *error = nullptr) = 0;
    virtual bool contains(const QString &label) const = 0;
    // Point non compressé X9.63 (65 octets) ; vide si la clé est absente.
    virtual QByteArray publicKey(const QString &label) const = 0;
    // Signature r ‖ s (64 octets) de SHA-256(message) ; vide en cas d'échec.
    virtual QByteArray sign(const QString &label, const QByteArray &message, QString *error = nullptr) const = 0;
    virtual bool remove(const QString &label) = 0;

    // Vrai si les octets de la clé privée peuvent sortir du magasin. Sert au
    // contrôle après création et aux essais.
    virtual bool privateKeyIsExportable(const QString &label) const = 0;

    // Magasin du système : le Trousseau de la session sur macOS.
    static std::unique_ptr<InstallationKeyStore> system();

    // Trousseau dédié, dans un fichier à part : pour les essais et l'autotest,
    // qui ne doivent jamais toucher au Trousseau de la session. Renvoie nul
    // (et renseigne `error`) si la plateforme ne le permet pas.
    static std::unique_ptr<InstallationKeyStore> temporaryKeychain(const QString &filePath, QString *error = nullptr);

    // Clés gardées en mémoire, perdues à l'arrêt : pour les essais seulement.
    static std::unique_ptr<InstallationKeyStore> memory();
};

} // namespace lyne
