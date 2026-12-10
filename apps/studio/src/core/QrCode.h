#pragma once

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QString>

namespace lyne {

// Générateur de QR codes (ISO/IEC 18004) pour le jumelage des télécommandes.
// Périmètre volontairement réduit : données en octets, correction d'erreur
// de niveau M, versions 1 à 9 (jusqu'à 180 octets), ce qui couvre largement
// une adresse de jumelage. Aucun service extérieur n'est sollicité.
class QrCode
{
public:
    static constexpr int kMaxBytes = 180;

    // Code vide (isValid() == false) si le texte dépasse la capacité.
    static QrCode encode(const QByteArray &data);
    static QrCode encode(const QString &text) { return encode(text.toUtf8()); }

    bool isValid() const { return m_size > 0; }
    int version() const { return m_version; }
    int size() const { return m_size; }  // modules par côté
    bool module(int x, int y) const { return m_modules.at(y * m_size + x); }

    // Image noire sur blanc avec la marge réglementaire de 4 modules.
    QImage toImage(int pixelsPerModule = 8) const;

private:
    int m_version = 0;
    int m_size = 0;
    QList<bool> m_modules;
};

} // namespace lyne
