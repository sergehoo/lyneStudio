#include "core/VariantListModel.h"

namespace lyne {

VariantListModel::VariantListModel(const QStringList &roles, const QString &keyRole, QObject *parent)
    : QAbstractListModel(parent)
    , m_roles(roles)
    , m_keyRole(keyRole)
{
}

int VariantListModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : int(m_rows.size());
}

QVariant VariantListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_rows.size())
        return {};
    const int roleIndex = role - Qt::UserRole - 1;
    if (roleIndex < 0 || roleIndex >= m_roles.size())
        return {};
    return m_rows.at(index.row()).toMap().value(m_roles.at(roleIndex));
}

QHash<int, QByteArray> VariantListModel::roleNames() const
{
    QHash<int, QByteArray> names;
    for (int i = 0; i < m_roles.size(); ++i)
        names.insert(Qt::UserRole + 1 + i, m_roles.at(i).toUtf8());
    return names;
}

QVariantMap VariantListModel::get(int row) const
{
    return (row >= 0 && row < m_rows.size()) ? m_rows.at(row).toMap() : QVariantMap();
}

int VariantListModel::indexOfKey(const QVariant &key) const
{
    for (int i = 0; i < m_rows.size(); ++i) {
        if (m_rows.at(i).toMap().value(m_keyRole) == key)
            return i;
    }
    return -1;
}

void VariantListModel::sync(const QVariantList &rows)
{
    // Mêmes lignes dans le même ordre : on ne signale que les valeurs modifiées.
    bool sameStructure = rows.size() == m_rows.size();
    for (int i = 0; sameStructure && i < rows.size(); ++i)
        sameStructure = rows.at(i).toMap().value(m_keyRole) == m_rows.at(i).toMap().value(m_keyRole);

    if (sameStructure) {
        for (int i = 0; i < rows.size(); ++i) {
            if (rows.at(i) != m_rows.at(i)) {
                m_rows[i] = rows.at(i);
                emit dataChanged(index(i), index(i));
            }
        }
        return;
    }

    const bool countDiffers = rows.size() != m_rows.size();
    beginResetModel();
    m_rows = rows;
    endResetModel();
    if (countDiffers)
        emit countChanged();
}

} // namespace lyne
