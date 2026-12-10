#pragma once

#include <QByteArray>
#include <QFile>
#include <QList>
#include <QString>
#include <QStringList>

namespace lyne {

// Lecture et écriture d'archives ZIP sans compression (« stockées »), le
// conteneur des paquets .lyne-show. Format standard : un paquet s'ouvre avec
// n'importe quel outil ZIP. Les médias étant déjà compressés, stocker sans
// recompresser ne coûte presque rien en taille et évite toute dépendance.
//
// Limites assumées (et vérifiées, avec un message clair) : pas de ZIP64,
// donc moins de 4 Gio par fichier et par archive, et 65 535 entrées au plus.

quint32 crc32(const QByteArray &data, quint32 seed = 0);

class ZipWriter
{
public:
    ZipWriter();
    ~ZipWriter();

    bool open(const QString &path);
    bool addData(const QString &name, const QByteArray &data);
    bool addFile(const QString &name, const QString &sourcePath);
    // Écrit le répertoire central. Sans cet appel, l'archive est inutilisable.
    bool close();
    // Abandonne et supprime le fichier partiel.
    void abort();

    QString errorString() const { return m_error; }
    qint64 bytesWritten() const { return m_file.pos(); }

private:
    struct Entry {
        QByteArray name;
        quint32 crc = 0;
        quint32 size = 0;
        quint32 offset = 0;
        quint16 dosTime = 0;
        quint16 dosDate = 0;
    };

    bool beginEntry(const QString &name, quint32 crc, qint64 size);
    bool fail(const QString &message);

    QFile m_file;
    QList<Entry> m_entries;
    QString m_error;
};

class ZipReader
{
public:
    struct Entry {
        QString name;
        quint32 crc = 0;
        qint64 size = 0;
        qint64 dataOffset = 0;
        quint16 method = 0;
    };

    bool open(const QString &path);

    QString errorString() const { return m_error; }
    const QList<Entry> &entries() const { return m_entries; }
    QStringList names() const;
    bool contains(const QString &name) const;
    qint64 size(const QString &name) const;

    // Contenu d'une entrée, contrôle d'intégrité compris. Refuse au-delà de maxBytes.
    QByteArray data(const QString &name, qint64 maxBytes = 64 * 1024 * 1024);
    // Extrait une entrée vers un fichier (qui ne doit pas exister), contrôle d'intégrité compris.
    bool extract(const QString &name, const QString &targetPath);

    // Un nom d'entrée sûr ne permet pas d'écrire hors du dossier de destination.
    static bool isSafeName(const QString &name);

private:
    const Entry *find(const QString &name) const;
    bool fail(const QString &message);

    QFile m_file;
    QList<Entry> m_entries;
    QString m_error;
};

} // namespace lyne
