// Plateformes sans magasin de clés protégé écrit pour Lyne : la clé du poste
// ne peut pas être gardée correctement, donc la synchronisation est fermée.

#include "cloud/InstallationKey.h"

#include <QCoreApplication>

namespace lyne {

namespace {

class UnavailableKeyStore final : public InstallationKeyStore
{
public:
    bool isAvailable() const override { return false; }
    QString description() const override
    {
        return QCoreApplication::translate("InstallationKey", "aucun magasin de clés protégé sur cette plateforme");
    }
    bool create(const QString &, QString *error) override
    {
        if (error)
            *error = description();
        return false;
    }
    bool contains(const QString &) const override { return false; }
    QByteArray publicKey(const QString &) const override { return {}; }
    QByteArray sign(const QString &, const QByteArray &, QString *error) const override
    {
        if (error)
            *error = description();
        return {};
    }
    bool remove(const QString &) override { return false; }
    bool privateKeyIsExportable(const QString &) const override { return false; }
};

} // namespace

std::unique_ptr<InstallationKeyStore> InstallationKeyStore::system()
{
    return std::make_unique<UnavailableKeyStore>();
}

std::unique_ptr<InstallationKeyStore> InstallationKeyStore::temporaryKeychain(const QString &, QString *error)
{
    if (error)
        *error = QCoreApplication::translate("InstallationKey", "aucun magasin de clés protégé sur cette plateforme");
    return nullptr;
}

} // namespace lyne
