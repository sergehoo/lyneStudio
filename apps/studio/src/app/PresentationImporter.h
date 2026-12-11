#pragma once

#include "content/PptxReader.h"
#include "media/MediaProbe.h"

#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QUrl>
#include <QVariantMap>

namespace lyne {

class Library;
class StudioController;

// Import d'une présentation PowerPoint, en deux temps : analyse (rapport de ce que deviendra
// chaque élément), puis import, au choix :
//   modifiable — chaque diapositive devient une diapositive Lyne (textes, images, formes, vidéo) ;
//   aplati     — chaque diapositive devient une image, dessinée par LibreOffice : l'apparence est
//                gardée, le texte n'est plus modifiable.
// Le fichier d'origine n'est jamais modifié ; une copie est gardée dans la bibliothèque du poste.
// L'analyse et les opérations longues tournent hors du fil principal.
class PresentationImporter : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool busy READ isBusy NOTIFY changed)
    Q_PROPERTY(QString stateText READ stateText NOTIFY changed)
    Q_PROPERTY(QVariantMap analysis READ analysis NOTIFY changed)
    Q_PROPERTY(bool flatAvailable READ isFlatAvailable NOTIFY changed)
    Q_PROPERTY(QString flatUnavailableReason READ flatUnavailableReason NOTIFY changed)

public:
    PresentationImporter(Library *library, StudioController *studio, QObject *parent = nullptr);
    ~PresentationImporter() override;

    bool isBusy() const { return m_busy; }
    QString stateText() const { return m_stateText; }
    QVariantMap analysis() const { return m_analysis.path.isEmpty() ? QVariantMap() : m_analysis.toVariant(); }
    bool isFlatAvailable() const;
    QString flatUnavailableReason() const;

    Q_INVOKABLE void analyze(const QUrl &file);
    Q_INVOKABLE void importEditable(const QString &rightsStatus);
    Q_INVOKABLE void importFlat(const QString &rightsStatus);
    Q_INVOKABLE void reset();

    // Pour les essais : analyse et import modifiable sans attendre (boucle d'événements locale).
    const PptxAnalysis &lastAnalysis() const { return m_analysis; }

signals:
    void changed();
    // Fin d'une analyse (ok : rapport prêt) ou d'un import (itemIndex : l'élément ajouté au déroulé).
    void analyzed(bool ok, const QString &message);
    void finished(bool ok, const QString &message, int itemIndex);

private:
    struct Extracted {
        int index = -1;           // rang dans PptxAnalysis::media (import modifiable) ou numéro de page (aplati)
        QString path;
        QString kind;
        qint64 size = 0;
        QSize dimensions;
        bool readable = true;
        QString note;
    };

    void setState(bool busy, const QString &text);
    void probeNextVideo();
    void finishEditable();
    void finishFlat(const QList<Extracted> &pages, const QString &error);
    QString keepOriginal() const;
    QString registerMedia(const Extracted &file, const QString &displayName);

    Library *m_library = nullptr;
    StudioController *m_studio = nullptr;
    PptxAnalysis m_analysis;
    bool m_busy = false;
    QString m_stateText;
    QString m_rights;
    QList<Extracted> m_extracted;
    QList<int> m_videosToProbe;
    QPointer<MediaProbe> m_probe;
    QFutureWatcher<PptxAnalysis> m_analysisWatcher;
    QFutureWatcher<QList<Extracted>> m_extractWatcher;
    QFutureWatcher<QPair<QList<Extracted>, QString>> m_flatWatcher;
};

} // namespace lyne
