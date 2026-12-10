#pragma once

#include <QObject>
#include <QString>

namespace lyne {

class Library;

// Réglages et message du retour scène (écran du présentateur). Chaque
// élément s'active séparément ; les choix sont conservés dans la
// bibliothèque locale.
class StageDisplay : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool showCurrent READ showCurrent WRITE setShowCurrent NOTIFY changed)
    Q_PROPERTY(bool showNext READ showNext WRITE setShowNext NOTIFY changed)
    Q_PROPERTY(bool showNotes READ showNotes WRITE setShowNotes NOTIFY changed)
    Q_PROPERTY(bool showClock READ showClock WRITE setShowClock NOTIFY changed)
    Q_PROPERTY(bool showTimer READ showTimer WRITE setShowTimer NOTIFY changed)
    // Miroir : le retour scène reproduit la sortie Assemblée au lieu de sa propre mise en page.
    Q_PROPERTY(bool mirror READ mirror WRITE setMirror NOTIFY changed)
    // Message privé de la régie vers la scène.
    Q_PROPERTY(QString message READ message WRITE setMessage NOTIFY changed)

public:
    explicit StageDisplay(Library *library, QObject *parent = nullptr);

    // À appeler une fois la bibliothèque ouverte.
    void load();

    bool showCurrent() const { return m_showCurrent; }
    bool showNext() const { return m_showNext; }
    bool showNotes() const { return m_showNotes; }
    bool showClock() const { return m_showClock; }
    bool showTimer() const { return m_showTimer; }
    bool mirror() const { return m_mirror; }
    QString message() const { return m_message; }

    void setShowCurrent(bool on) { set(m_showCurrent, on); }
    void setShowNext(bool on) { set(m_showNext, on); }
    void setShowNotes(bool on) { set(m_showNotes, on); }
    void setShowClock(bool on) { set(m_showClock, on); }
    void setShowTimer(bool on) { set(m_showTimer, on); }
    void setMirror(bool on) { set(m_mirror, on); }
    void setMessage(const QString &message);

signals:
    void changed();

private:
    void set(bool &field, bool value);
    void save();

    Library *m_library = nullptr;
    bool m_showCurrent = true;
    bool m_showNext = true;
    bool m_showNotes = true;
    bool m_showClock = true;
    bool m_showTimer = true;
    bool m_mirror = false;
    QString m_message;
};

} // namespace lyne
