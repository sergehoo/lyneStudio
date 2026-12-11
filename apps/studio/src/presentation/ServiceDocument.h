#pragma once

#include "data/Model.h"

#include <QObject>

namespace lyne {

class Library;

// Service ouvert dans la régie. Toute modification est enregistrée aussitôt
// dans la bibliothèque (pas d'état « non enregistré ») et peut être annulée :
// supprimer un élément du déroulé par erreur se rattrape avec Annuler.
class ServiceDocument : public QObject
{
    Q_OBJECT

public:
    static constexpr int kUndoLimit = 100;

    explicit ServiceDocument(Library *library, QObject *parent = nullptr);

    bool isOpen() const { return !m_service.id.isEmpty(); }
    const Service &service() const { return m_service; }
    QString lastError() const { return m_lastError; }

    // --- Cycle de vie --------------------------------------------------------
    bool create(const QString &name, const QDate &date = {});
    bool open(const QString &serviceId);
    bool saveAs(const QString &newName);   // copie sous un nouveau nom, qui devient le service ouvert
    void close();

    // --- Propriétés du service -------------------------------------------------
    bool setName(const QString &name);
    bool setDate(const QDate &date);
    bool setStatus(const QString &status);
    bool setThemeId(const QString &themeId);
    bool setNotes(const QString &notes);

    // Remplace le contenu du service ouvert (nom, date, thème, notes, déroulé)
    // par celui d'une autre version du MÊME service, reçue de Lyne Admin.
    // Annulable comme toute autre modification ; l'état du direct est gardé.
    bool replaceContent(const Service &incoming, const QString &description);
    // Ajoute plusieurs éléments d'un coup (une seule étape à annuler) ; renvoie l'index du premier.
    int addItems(const QList<ServiceItem> &items, int position, const QString &description);

    // --- Déroulé -----------------------------------------------------------------
    // position < 0 ou au-delà de la fin : ajout en fin de déroulé. Renvoie l'index, ou -1.
    int addItem(const ServiceItem &item, int position = -1);
    bool removeItem(int index);
    int duplicateItem(int index);          // renvoie l'index de la copie, ou -1
    bool moveItem(int from, int to);
    bool updateItem(int index, const ServiceItem &item, const QString &description = {});
    bool setItemHidden(int index, bool hidden);

    // --- Diapositives ------------------------------------------------------------
    int addSlide(int itemIndex, const Slide &slide, int position = -1);
    bool removeSlide(int itemIndex, int slideIndex);
    int duplicateSlide(int itemIndex, int slideIndex);
    bool moveSlide(int itemIndex, int from, int to);
    bool updateSlide(int itemIndex, int slideIndex, const Slide &slide, const QString &description = {});

    // --- Annulation -----------------------------------------------------------------
    bool canUndo() const { return !m_undo.isEmpty(); }
    bool canRedo() const { return !m_redo.isEmpty(); }
    QString undoText() const;   // description de l'action qui serait annulée
    QString redoText() const;
    bool undo();
    bool redo();

signals:
    void opened();
    void closed();
    // Contenu modifié (déroulé, diapositives ou propriétés) et enregistré.
    void changed();
    void saveFailed(const QString &message);

private:
    struct Snapshot {
        Service service;
        QString description;
    };

    bool validItem(int index) const { return index >= 0 && index < m_service.items.size(); }
    bool validSlide(int itemIndex, int slideIndex) const;
    void remember(const QString &description);
    bool commit();
    bool fail(const QString &message);
    void regenerateIds(ServiceItem &item) const;

    Library *m_library = nullptr;
    Service m_service;
    QList<Snapshot> m_undo;
    QList<Snapshot> m_redo;
    QString m_lastError;
};

} // namespace lyne
