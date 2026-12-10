#pragma once

#include "data/Model.h"
#include "media/MediaProbe.h"

#include <QObject>
#include <QProcess>
#include <QUrl>

namespace lyne {

class Library;

// Import d'un média dans la bibliothèque, toujours précédé d'un test de
// décodage réel. Un fichier illisible n'est pas ajouté : l'opérateur est
// prévenu, l'original n'est jamais modifié, et une conversion hors direct
// vers H.264/AAC (MP4) est proposée quand l'outil ffmpeg est installé sur
// le poste.
class MediaImporter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ isBusy NOTIFY stateChanged)
    Q_PROPERTY(QString stateText READ stateText NOTIFY stateChanged)
    Q_PROPERTY(bool converterAvailable READ isConverterAvailable CONSTANT)
    // Dernier fichier refusé pour format non pris en charge, convertible à la demande.
    Q_PROPERTY(QUrl convertibleSource READ convertibleSource NOTIFY stateChanged)

public:
    explicit MediaImporter(Library *library, QObject *parent = nullptr);
    ~MediaImporter() override;

    bool isBusy() const { return m_state != State::Idle; }
    QString stateText() const;
    bool isConverterAvailable() const { return !m_converterPath.isEmpty(); }
    QUrl convertibleSource() const { return m_convertible; }

    // Teste puis ajoute le fichier. `copy` : conserve une copie dans le
    // répertoire géré par Lyne au lieu de référencer le fichier en place.
    Q_INVOKABLE void importFile(const QUrl &source, const QString &rightsStatus, bool copy);

    // Convertit le dernier fichier refusé puis importe la copie convertie.
    Q_INVOKABLE void convertAndImport(const QString &rightsStatus);

    // Relie une fiche existante à un nouvel emplacement, après test de décodage.
    Q_INVOKABLE void relink(const QString &mediaId, const QUrl &newLocation);

    Q_INVOKABLE void cancel();

signals:
    void stateChanged();
    // ok == false : `message` dit pourquoi, et rien n'a été ajouté.
    void finished(bool ok, const QString &message, const QString &mediaId);

private:
    enum class State { Idle, Probing, Copying, Converting };

    void onProbeFinished(const MediaProbeResult &result);
    void storeAsset(const MediaProbeResult &result, const QString &path, bool managed);
    void startCopy(const MediaProbeResult &result);
    void finish(bool ok, const QString &message, const QString &mediaId = {});
    void setState(State state);
    QString managedPathFor(const QString &sourcePath, const QString &suffix = {}) const;

    Library *m_library = nullptr;
    MediaProbe m_probe;
    QProcess *m_process = nullptr;
    State m_state = State::Idle;
    QString m_converterPath;
    QUrl m_source;
    QUrl m_convertible;
    QString m_originalName;       // nom affiché, repris du fichier d'origine
    QString m_originalSource;     // provenance : chemin du fichier d'origine
    QString m_rightsStatus;
    QString m_relinkId;
    QString m_convertedPath;
    bool m_copy = false;
    bool m_probingConverted = false;
};

} // namespace lyne
