#pragma once

#include <QList>
#include <QString>

namespace lyne {

// Les caméras que le poste propose (intégrée, USB, iPhone en Continuity Camera) et ce qui empêche d'en utiliser une.
// La session du direct ne parle qu'à cette interface : les essais lui donnent un annuaire simulé, l'application celui
// du système (SourcePool).
class CameraDirectory
{
public:
    struct Camera {
        QString id;
        QString name;
    };

    virtual ~CameraDirectory() = default;
    virtual QList<Camera> availableCameras() const = 0;
    // Vide si la caméra est utilisable ; sinon la raison, en clair (absente, accès non autorisé…).
    virtual QString cameraRefusal(const QString &id) const = 0;
    // L'adresse que les surfaces donnent au pool des sources pour afficher cette caméra (une source réseau a la sienne).
    static QString sourceOf(const QString &id) { return QStringLiteral("camera:") + id; }
    virtual QString sourceFor(const QString &id) const { return sourceOf(id); }
};

} // namespace lyne
