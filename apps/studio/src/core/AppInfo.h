#pragma once

#include <QCoreApplication>
#include <QObject>
#include <QString>
#include <QSysInfo>

namespace lyne {

// Informations de version exposées à l'interface (boîte « À propos »).
class AppInfo : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString system READ system CONSTANT)

public:
    using QObject::QObject;

    QString version() const { return QCoreApplication::applicationVersion(); }
    QString qtVersion() const { return QString::fromLatin1(qVersion()); }
    QString system() const
    {
        return QStringLiteral("%1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
    }
};

} // namespace lyne
