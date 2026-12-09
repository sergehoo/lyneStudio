#pragma once

#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QString>

namespace lyne {

// État du direct pour la preuve technique : une courte suite de diapositives
// de démonstration, le mode de contenu et les sécurités d'affichage. C'est
// l'embryon de la session live du MVP ; il vit entièrement sur le poste.
class LiveState : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int slideIndex READ slideIndex NOTIFY changed)
    Q_PROPERTY(int slideCount READ slideCount NOTIFY changed)
    Q_PROPERTY(QString slideTitle READ slideTitle NOTIFY changed)
    Q_PROPERTY(QString slideBody READ slideBody NOTIFY changed)
    Q_PROPERTY(bool hasNext READ hasNext NOTIFY changed)
    Q_PROPERTY(bool hasPrevious READ hasPrevious NOTIFY changed)
    Q_PROPERTY(QString nextTitle READ nextTitle NOTIFY changed)
    Q_PROPERTY(QString nextBody READ nextBody NOTIFY changed)
    Q_PROPERTY(QString contentMode READ contentMode NOTIFY changed)
    Q_PROPERTY(bool black READ isBlack NOTIFY changed)
    Q_PROPERTY(bool safety READ isSafety NOTIFY changed)
    Q_PROPERTY(bool textCleared READ isTextCleared NOTIFY changed)
    // Compteur de modifications : permet aux vues de se rafraîchir quand un
    // texte de diapositive change sans que l'index bouge.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(QString safetyTitle READ safetyTitle CONSTANT)
    Q_PROPERTY(QString safetyBody READ safetyBody CONSTANT)

public:
    struct Slide {
        QString title;
        QString body;
    };

    explicit LiveState(QObject *parent = nullptr);

    int slideIndex() const { return m_index; }
    int slideCount() const { return int(m_slides.size()); }
    QString slideTitle() const;
    QString slideBody() const;
    bool hasNext() const { return m_index + 1 < m_slides.size(); }
    bool hasPrevious() const { return m_index > 0; }
    QString nextTitle() const;
    QString nextBody() const;

    // "slide" (diapositive), "pattern" (mire de test) ou "video".
    QString contentMode() const { return m_mode; }
    bool isBlack() const { return m_black; }
    bool isSafety() const { return m_safety; }
    bool isTextCleared() const { return m_textCleared; }
    int revision() const { return m_revision; }
    QString safetyTitle() const;
    QString safetyBody() const;

    // Les commandes renvoient false quand elles n'ont rien pu faire : une
    // télécommande ne doit jamais annoncer un succès qui n'a pas eu lieu.
    Q_INVOKABLE bool next();
    Q_INVOKABLE bool previous();
    Q_INVOKABLE bool goTo(int index);
    Q_INVOKABLE bool setContentMode(const QString &mode);
    Q_INVOKABLE void setBlack(bool on);
    Q_INVOKABLE void toggleBlack();
    Q_INVOKABLE void setSafety(bool on);
    Q_INVOKABLE void toggleSafety();
    Q_INVOKABLE void setTextCleared(bool on);
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE bool setSlideText(int index, const QString &title, const QString &body);

    Q_INVOKABLE QString titleAt(int index) const;
    Q_INVOKABLE QString bodyAt(int index) const;

    // Photographie de l'état, diffusée aux télécommandes jumelées.
    QJsonObject snapshot() const;

signals:
    void changed();

private:
    QList<Slide> m_slides;
    int m_index = 0;
    int m_revision = 0;
    QString m_mode = QStringLiteral("slide");
    bool m_black = false;
    bool m_safety = false;
    bool m_textCleared = false;
};

} // namespace lyne
