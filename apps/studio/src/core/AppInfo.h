#pragma once

#include <QCoreApplication>
#include <QObject>
#include <QString>
#include <QSysInfo>

namespace lyne {

// Informations de version et état de démarrage exposés à l'interface.
class AppInfo : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString qtVersion READ qtVersion CONSTANT)
    Q_PROPERTY(QString system READ system CONSTANT)
    // Non vide si la bibliothèque locale n'a pas pu s'ouvrir : l'interface
    // l'affiche au lieu de laisser l'opérateur travailler sans enregistrement.
    Q_PROPERTY(QString startupError READ startupError NOTIFY startupErrorChanged)

public:
    using QObject::QObject;

    QString version() const { return QCoreApplication::applicationVersion(); }
    QString qtVersion() const { return QString::fromLatin1(qVersion()); }
    QString system() const
    {
        return QStringLiteral("%1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::currentCpuArchitecture());
    }

    QString startupError() const { return m_startupError; }
    void setStartupError(const QString &error)
    {
        m_startupError = error;
        emit startupErrorChanged();
    }

signals:
    void startupErrorChanged();

private:
    QString m_startupError;
};

} // namespace lyne
