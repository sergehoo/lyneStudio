#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QVariantList>

namespace lyne {

// Modèle de liste générique pour QML : chaque ligne est une table de
// valeurs dont les clés sont les rôles. sync() applique une nouvelle liste
// en ne signalant que ce qui a changé : tant que les lignes gardent les
// mêmes identifiants dans le même ordre, la vue conserve sa position de
// défilement (indispensable pendant un direct).
class VariantListModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY countChanged)

public:
    // `roles` : clés exposées à QML. `keyRole` : clé qui identifie une ligne.
    VariantListModel(const QStringList &roles, const QString &keyRole, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    int count() const { return int(m_rows.size()); }
    const QVariantList &rows() const { return m_rows; }
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfKey(const QVariant &key) const;

    void sync(const QVariantList &rows);

signals:
    void countChanged();

private:
    QStringList m_roles;
    QString m_keyRole;
    QVariantList m_rows;
};

} // namespace lyne
