#pragma once

#include <QObject>

namespace lyne {

// L'horloge commune des sorties : monotone (insensible aux réglages de l'heure du poste), la même pour toutes
// les fenêtres. Ce qui bouge en continu (bande défilante) s'y cale : chaque sortie calcule la même image.
class SceneClock : public QObject
{
    Q_OBJECT
public:
    using QObject::QObject;
    static qint64 nowMs();
    Q_INVOKABLE double now() const { return double(nowMs()); }
};

} // namespace lyne
