#include "cloud/InstallationKey.h"

#include "core/EcdsaP256.h"

#include <QCoreApplication>
#include <QHash>

namespace lyne {

namespace {

class MemoryKeyStore final : public InstallationKeyStore
{
public:
    bool isAvailable() const override { return EcdsaP256::isSupported(); }
    QString description() const override { return QCoreApplication::translate("InstallationKey", "mémoire (essais)"); }

    bool create(const QString &label, QString *error) override
    {
        if (m_keys.contains(label)) {
            if (error)
                *error = QCoreApplication::translate("InstallationKey", "Une clé existe déjà sous cette étiquette.");
            return false;
        }
        const EcdsaP256::KeyPair pair = EcdsaP256::KeyPair::generate();
        if (!pair.isValid()) {
            if (error)
                *error = QCoreApplication::translate("InstallationKey", "Le système n'a pas pu créer la clé.");
            return false;
        }
        m_keys.insert(label, pair);
        return true;
    }

    bool contains(const QString &label) const override { return m_keys.contains(label); }
    QByteArray publicKey(const QString &label) const override { return m_keys.value(label).publicKey(); }

    QByteArray sign(const QString &label, const QByteArray &message, QString *error) const override
    {
        const QByteArray signature = m_keys.value(label).sign(message);
        if (signature.isEmpty() && error)
            *error = QCoreApplication::translate("InstallationKey", "Clé du poste introuvable.");
        return signature;
    }

    bool remove(const QString &label) override { return m_keys.remove(label) > 0; }
    bool privateKeyIsExportable(const QString &) const override { return false; }

private:
    QHash<QString, EcdsaP256::KeyPair> m_keys;
};

} // namespace

std::unique_ptr<InstallationKeyStore> InstallationKeyStore::memory()
{
    return std::make_unique<MemoryKeyStore>();
}

} // namespace lyne
