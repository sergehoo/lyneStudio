#include "core/ZipStore.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QtEndian>

#include <array>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::Zip", text);
}

constexpr quint32 kLocalSignature = 0x04034b50;
constexpr quint32 kCentralSignature = 0x02014b50;
constexpr quint32 kEndSignature = 0x06054b50;
constexpr quint16 kVersion = 20;
constexpr quint16 kUtf8Flag = 0x0800;
constexpr qint64 kMaxSize = 0xFFFFFFFELL;  // au-delà il faudrait ZIP64
constexpr int kMaxEntries = 65534;
constexpr qint64 kChunk = 1024 * 1024;

const std::array<quint32, 256> &crcTable()
{
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> values {};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int bit = 0; bit < 8; ++bit)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            values[i] = c;
        }
        return values;
    }();
    return table;
}

void put16(QByteArray &buffer, quint16 value)
{
    char bytes[2];
    qToLittleEndian(value, bytes);
    buffer.append(bytes, 2);
}

void put32(QByteArray &buffer, quint32 value)
{
    char bytes[4];
    qToLittleEndian(value, bytes);
    buffer.append(bytes, 4);
}

quint16 get16(const QByteArray &buffer, qsizetype offset)
{
    return qFromLittleEndian<quint16>(buffer.constData() + offset);
}

quint32 get32(const QByteArray &buffer, qsizetype offset)
{
    return qFromLittleEndian<quint32>(buffer.constData() + offset);
}

} // namespace

quint32 crc32(const QByteArray &data, quint32 seed)
{
    const auto &table = crcTable();
    quint32 crc = seed ^ 0xFFFFFFFFu;
    for (const char byte : data)
        crc = table[(crc ^ quint8(byte)) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

// --- Écriture --------------------------------------------------------------------

ZipWriter::ZipWriter() = default;

ZipWriter::~ZipWriter()
{
    if (m_file.isOpen())
        abort();  // une archive non terminée ne doit pas passer pour valide
}

bool ZipWriter::fail(const QString &message)
{
    m_error = message;
    return false;
}

bool ZipWriter::open(const QString &path)
{
    m_entries.clear();
    m_error.clear();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return fail(tr("Impossible d'écrire %1 : %2").arg(path, m_file.errorString()));
    return true;
}

void ZipWriter::abort()
{
    if (m_file.isOpen())
        m_file.close();
    m_file.remove();
}

bool ZipWriter::beginEntry(const QString &name, quint32 crc, qint64 size)
{
    if (!m_file.isOpen())
        return fail(tr("Archive non ouverte."));
    if (!ZipReader::isSafeName(name))
        return fail(tr("Nom d'entrée refusé : %1").arg(name));
    if (m_entries.size() >= kMaxEntries)
        return fail(tr("Trop de fichiers pour une archive (limite : %1).").arg(kMaxEntries));
    if (size > kMaxSize || m_file.pos() + size > kMaxSize)
        return fail(tr("« %1 » dépasse la limite de 4 Gio d'un paquet.").arg(name));

    const QDateTime now = QDateTime::currentDateTime();
    Entry entry;
    entry.name = name.toUtf8();
    entry.crc = crc;
    entry.size = quint32(size);
    entry.offset = quint32(m_file.pos());
    entry.dosTime = quint16((now.time().hour() << 11) | (now.time().minute() << 5) | (now.time().second() / 2));
    entry.dosDate = quint16(((now.date().year() - 1980) << 9) | (now.date().month() << 5) | now.date().day());

    QByteArray header;
    put32(header, kLocalSignature);
    put16(header, kVersion);
    put16(header, kUtf8Flag);
    put16(header, 0);  // méthode 0 : stocké
    put16(header, entry.dosTime);
    put16(header, entry.dosDate);
    put32(header, entry.crc);
    put32(header, entry.size);
    put32(header, entry.size);
    put16(header, quint16(entry.name.size()));
    put16(header, 0);
    header.append(entry.name);
    if (m_file.write(header) != header.size())
        return fail(tr("Écriture interrompue : %1").arg(m_file.errorString()));

    m_entries.append(entry);
    return true;
}

bool ZipWriter::addData(const QString &name, const QByteArray &data)
{
    if (!beginEntry(name, crc32(data), data.size()))
        return false;
    if (m_file.write(data) != data.size())
        return fail(tr("Écriture interrompue : %1").arg(m_file.errorString()));
    return true;
}

bool ZipWriter::addFile(const QString &name, const QString &sourcePath)
{
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly))
        return fail(tr("Impossible de lire %1 : %2").arg(sourcePath, source.errorString()));

    // Première passe : somme de contrôle et taille.
    quint32 crc = 0;
    qint64 size = 0;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(kChunk);
        crc = crc32(chunk, crc);
        size += chunk.size();
    }

    if (!beginEntry(name, crc, size))
        return false;

    // Seconde passe : copie.
    source.seek(0);
    qint64 copied = 0;
    while (!source.atEnd()) {
        const QByteArray chunk = source.read(kChunk);
        if (m_file.write(chunk) != chunk.size())
            return fail(tr("Écriture interrompue : %1").arg(m_file.errorString()));
        copied += chunk.size();
    }
    if (copied != size)
        return fail(tr("« %1 » a changé pendant l'export.").arg(sourcePath));
    return true;
}

bool ZipWriter::close()
{
    if (!m_file.isOpen())
        return fail(tr("Archive non ouverte."));

    const qint64 directoryOffset = m_file.pos();
    QByteArray directory;
    for (const Entry &entry : std::as_const(m_entries)) {
        put32(directory, kCentralSignature);
        put16(directory, kVersion);   // créé par
        put16(directory, kVersion);   // requis pour extraire
        put16(directory, kUtf8Flag);
        put16(directory, 0);
        put16(directory, entry.dosTime);
        put16(directory, entry.dosDate);
        put32(directory, entry.crc);
        put32(directory, entry.size);
        put32(directory, entry.size);
        put16(directory, quint16(entry.name.size()));
        put16(directory, 0);  // champ supplémentaire
        put16(directory, 0);  // commentaire
        put16(directory, 0);  // disque
        put16(directory, 0);  // attributs internes
        put32(directory, 0);  // attributs externes
        put32(directory, entry.offset);
        directory.append(entry.name);
    }
    if (directoryOffset + directory.size() > kMaxSize) {
        abort();
        return fail(tr("L'archive dépasse la limite de 4 Gio d'un paquet."));
    }

    QByteArray end;
    put32(end, kEndSignature);
    put16(end, 0);
    put16(end, 0);
    put16(end, quint16(m_entries.size()));
    put16(end, quint16(m_entries.size()));
    put32(end, quint32(directory.size()));
    put32(end, quint32(directoryOffset));
    put16(end, 0);

    const bool written = m_file.write(directory) == directory.size() && m_file.write(end) == end.size() && m_file.flush();
    m_file.close();
    if (!written) {
        m_file.remove();
        return fail(tr("Écriture de l'archive interrompue : %1").arg(m_file.errorString()));
    }
    return true;
}

// --- Lecture -----------------------------------------------------------------------

bool ZipReader::fail(const QString &message)
{
    m_error = message;
    return false;
}

bool ZipReader::isSafeName(const QString &name)
{
    if (name.isEmpty() || name.startsWith(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))
        || name.contains(QLatin1Char(':')) || name.contains(QChar(0)))
        return false;
    const QStringList parts = name.split(QLatin1Char('/'));
    for (const QString &part : parts) {
        if (part.isEmpty() || part == QLatin1String(".") || part == QLatin1String(".."))
            return false;
    }
    return true;
}

bool ZipReader::open(const QString &path)
{
    m_entries.clear();
    m_error.clear();
    if (m_file.isOpen())
        m_file.close();
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly))
        return fail(tr("Impossible d'ouvrir %1 : %2").arg(path, m_file.errorString()));

    // La fin du répertoire central se trouve dans les derniers octets du fichier.
    const qint64 fileSize = m_file.size();
    const qint64 tailSize = qMin<qint64>(fileSize, 22 + 65535);
    m_file.seek(fileSize - tailSize);
    const QByteArray tail = m_file.read(tailSize);
    qsizetype endAt = -1;
    for (qsizetype i = tail.size() - 22; i >= 0; --i) {
        if (get32(tail, i) == kEndSignature) {
            endAt = i;
            break;
        }
    }
    if (endAt < 0)
        return fail(tr("Ce fichier n'est pas une archive lisible (fin d'archive introuvable)."));

    const int count = get16(tail, endAt + 10);
    const quint32 directorySize = get32(tail, endAt + 12);
    const quint32 directoryOffset = get32(tail, endAt + 16);
    if (directoryOffset == 0xFFFFFFFFu || qint64(directoryOffset) + directorySize > fileSize)
        return fail(tr("Archive endommagée ou au format ZIP64, non pris en charge."));

    m_file.seek(directoryOffset);
    const QByteArray directory = m_file.read(directorySize);
    qsizetype at = 0;
    for (int i = 0; i < count; ++i) {
        if (at + 46 > directory.size() || get32(directory, at) != kCentralSignature)
            return fail(tr("Archive endommagée (répertoire central illisible)."));

        Entry entry;
        entry.method = get16(directory, at + 10);
        entry.crc = get32(directory, at + 16);
        const quint32 compressedSize = get32(directory, at + 20);
        entry.size = get32(directory, at + 24);
        const int nameLength = get16(directory, at + 28);
        const int extraLength = get16(directory, at + 30);
        const int commentLength = get16(directory, at + 32);
        const quint32 localOffset = get32(directory, at + 42);
        if (at + 46 + nameLength > directory.size())
            return fail(tr("Archive endommagée (nom d'entrée tronqué)."));
        entry.name = QString::fromUtf8(directory.mid(at + 46, nameLength));
        at += 46 + nameLength + extraLength + commentLength;

        if (entry.name.endsWith(QLatin1Char('/')))
            continue;  // entrée de dossier, sans contenu
        if (entry.method == 0 && compressedSize != entry.size)
            return fail(tr("Archive endommagée (tailles incohérentes pour « %1 »).").arg(entry.name));

        // L'emplacement des données suit l'en-tête local, de longueur variable.
        m_file.seek(localOffset);
        const QByteArray local = m_file.read(30);
        if (local.size() != 30 || get32(local, 0) != kLocalSignature)
            return fail(tr("Archive endommagée (en-tête de « %1 » illisible).").arg(entry.name));
        entry.dataOffset = qint64(localOffset) + 30 + get16(local, 26) + get16(local, 28);
        if (entry.dataOffset + entry.size > fileSize)
            return fail(tr("Archive endommagée (« %1 » dépasse la fin du fichier).").arg(entry.name));

        m_entries.append(entry);
    }
    return true;
}

QStringList ZipReader::names() const
{
    QStringList list;
    for (const Entry &entry : m_entries)
        list << entry.name;
    return list;
}

const ZipReader::Entry *ZipReader::find(const QString &name) const
{
    for (const Entry &entry : m_entries) {
        if (entry.name == name)
            return &entry;
    }
    return nullptr;
}

bool ZipReader::contains(const QString &name) const
{
    return find(name) != nullptr;
}

qint64 ZipReader::size(const QString &name) const
{
    const Entry *entry = find(name);
    return entry ? entry->size : -1;
}

QByteArray ZipReader::data(const QString &name, qint64 maxBytes)
{
    const Entry *entry = find(name);
    if (!entry) {
        fail(tr("« %1 » est absent de l'archive.").arg(name));
        return {};
    }
    if (entry->method != 0) {
        fail(tr("« %1 » est compressé : seules les archives sans compression sont prises en charge.").arg(name));
        return {};
    }
    if (entry->size > maxBytes) {
        fail(tr("« %1 » est trop volumineux pour être lu en mémoire.").arg(name));
        return {};
    }
    m_file.seek(entry->dataOffset);
    const QByteArray bytes = m_file.read(entry->size);
    if (bytes.size() != entry->size || crc32(bytes) != entry->crc) {
        fail(tr("« %1 » est endommagé (somme de contrôle incorrecte).").arg(name));
        return {};
    }
    return bytes;
}

bool ZipReader::extract(const QString &name, const QString &targetPath)
{
    const Entry *entry = find(name);
    if (!entry)
        return fail(tr("« %1 » est absent de l'archive.").arg(name));
    if (entry->method != 0)
        return fail(tr("« %1 » est compressé : seules les archives sans compression sont prises en charge.").arg(name));
    if (QFile::exists(targetPath))
        return fail(tr("%1 existe déjà : rien n'est écrasé.").arg(targetPath));

    QFile target(targetPath);
    if (!target.open(QIODevice::WriteOnly))
        return fail(tr("Impossible d'écrire %1 : %2").arg(targetPath, target.errorString()));

    m_file.seek(entry->dataOffset);
    qint64 remaining = entry->size;
    quint32 crc = 0;
    while (remaining > 0) {
        const QByteArray chunk = m_file.read(qMin(remaining, kChunk));
        if (chunk.isEmpty() || target.write(chunk) != chunk.size()) {
            target.close();
            target.remove();
            return fail(tr("Extraction de « %1 » interrompue.").arg(name));
        }
        crc = crc32(chunk, crc);
        remaining -= chunk.size();
    }
    target.close();

    if (crc != entry->crc) {
        target.remove();  // on ne garde pas un fichier corrompu
        return fail(tr("« %1 » est endommagé (somme de contrôle incorrecte).").arg(name));
    }
    return true;
}

} // namespace lyne
