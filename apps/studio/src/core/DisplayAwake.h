#pragma once

#include <QObject>
#include <QString>

namespace lyne {

// Garde les écrans allumés tant qu'une sortie est ouverte ou qu'un service
// est à l'antenne.
//
// Sans cela, le système éteint les écrans après quelques minutes sans geste
// de l'opérateur — ce qui est exactement la situation d'un direct : une
// diapositive fixe pendant un chant ou une prédication. Constat du
// 10 décembre 2026 : écran en veille, macOS ne livre plus non plus les
// images vidéo décodées.
//
// Quand la demande devient nécessaire, les écrans déjà en veille sont
// rallumés : empêcher la veille ne suffit pas à les réveiller.
//
// La demande est rendue dès qu'elle n'est plus nécessaire : au repos, le
// poste retrouve sa mise en veille habituelle.
class DisplayAwake : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool supported READ isSupported CONSTANT)
    Q_PROPERTY(bool needed READ isNeeded NOTIFY changed)
    Q_PROPERTY(bool active READ isActive NOTIFY changed)
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)

public:
    // Nom sous lequel la demande apparaît dans « pmset -g assertions ».
    static QString assertionName();

    explicit DisplayAwake(QObject *parent = nullptr);
    ~DisplayAwake() override;

    bool isSupported() const;
    bool isNeeded() const { return m_needed; }
    // La demande est-elle réellement tenue par le système ?
    bool isActive() const { return m_assertion != 0; }
    // Vide au repos ; sinon ce que l'opérateur doit savoir.
    QString statusText() const;

    void setNeeded(bool needed);

signals:
    void changed();

private:
    bool m_needed = false;
    quint32 m_assertion = 0;
};

} // namespace lyne
