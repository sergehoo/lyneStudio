#pragma once

#include "media/MediaProbe.h"

#include <QObject>
#include <QString>
#include <QUrl>

namespace lyne {

// Façade « import de média » pour l'interface : on teste réellement le
// décodage d'un fichier avant de proposer de l'envoyer dans le direct.
class MediaLab : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool probing READ isProbing NOTIFY changed)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY changed)
    Q_PROPERTY(bool lastOk READ lastOk NOTIFY changed)
    Q_PROPERTY(QString lastKind READ lastKind NOTIFY changed)
    Q_PROPERTY(QString lastSummary READ lastSummary NOTIFY changed)
    Q_PROPERTY(QUrl lastSource READ lastSource NOTIFY changed)
    Q_PROPERTY(QString lastFileName READ lastFileName NOTIFY changed)

public:
    explicit MediaLab(QObject *parent = nullptr);

    bool isProbing() const { return m_probing; }
    bool hasResult() const { return m_hasResult; }
    bool lastOk() const { return m_result.ok; }
    QString lastKind() const { return m_result.kind; }
    QString lastSummary() const;
    QUrl lastSource() const { return m_source; }
    QString lastFileName() const;
    const MediaProbeResult &lastResult() const { return m_result; }

    // Accepte une URL file:// ou un chemin local saisi à la main.
    Q_INVOKABLE void probe(const QString &pathOrUrl);
    Q_INVOKABLE static QUrl toUrl(const QString &pathOrUrl);

signals:
    void changed();
    void probeFinished(bool ok);

private:
    MediaProbe m_probe;
    MediaProbeResult m_result;
    QUrl m_source;
    bool m_probing = false;
    bool m_hasResult = false;
};

} // namespace lyne
