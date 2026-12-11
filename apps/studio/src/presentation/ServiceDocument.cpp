#include "presentation/ServiceDocument.h"

#include "core/Journal.h"
#include "data/Library.h"

namespace lyne {

namespace {
const QString kCategory = QStringLiteral("service");
}

ServiceDocument::ServiceDocument(Library *library, QObject *parent)
    : QObject(parent)
    , m_library(library)
{
}

bool ServiceDocument::fail(const QString &message)
{
    m_lastError = message;
    return false;
}

bool ServiceDocument::validSlide(int itemIndex, int slideIndex) const
{
    return validItem(itemIndex) && slideIndex >= 0 && slideIndex < m_service.items.at(itemIndex).slides.size();
}

// --- Cycle de vie ----------------------------------------------------------------

bool ServiceDocument::create(const QString &name, const QDate &date)
{
    Service service;
    service.id = newId();
    service.name = name.trimmed();
    service.date = date.isValid() ? date : QDate::currentDate();
    service.themeId = m_library->defaultThemeId();
    if (service.name.isEmpty())
        return fail(tr("Le nom du service est obligatoire."));
    if (!m_library->saveService(service))
        return fail(m_library->lastError());

    close();
    m_service = service;
    logInfo(kCategory, tr("Service créé : %1").arg(service.name));
    emit opened();
    emit changed();
    return true;
}

bool ServiceDocument::open(const QString &serviceId)
{
    const Service service = m_library->service(serviceId);
    if (service.id.isEmpty())
        return fail(tr("Service introuvable dans la bibliothèque."));

    close();
    m_service = service;
    logInfo(kCategory, tr("Service ouvert : %1 (%n élément(s))", nullptr, int(service.items.size())).arg(service.name));
    emit opened();
    emit changed();
    return true;
}

bool ServiceDocument::saveAs(const QString &newName)
{
    if (!isOpen())
        return fail(tr("Aucun service ouvert."));
    if (newName.trimmed().isEmpty())
        return fail(tr("Le nom du service est obligatoire."));

    // Copie indépendante : nouveaux identifiants, pour que les deux services
    // puissent diverger et se synchroniser séparément.
    Service copy = m_service;
    copy.id = newId();
    copy.name = newName.trimmed();
    copy.status = QStringLiteral("preparation");
    for (ServiceItem &item : copy.items)
        regenerateIds(item);
    if (!m_library->saveService(copy))
        return fail(m_library->lastError());

    m_undo.clear();
    m_redo.clear();
    m_service = copy;
    logInfo(kCategory, tr("Service enregistré sous : %1").arg(copy.name));
    emit opened();
    emit changed();
    return true;
}

void ServiceDocument::close()
{
    if (!isOpen())
        return;
    m_service = Service();
    m_undo.clear();
    m_redo.clear();
    emit closed();
}

void ServiceDocument::regenerateIds(ServiceItem &item) const
{
    item.id = newId();
    for (Slide &slide : item.slides)
        slide.id = newId();
}

// --- Enregistrement et annulation ------------------------------------------------

void ServiceDocument::remember(const QString &description)
{
    m_undo.append({ m_service, description });
    if (m_undo.size() > kUndoLimit)
        m_undo.removeFirst();
    m_redo.clear();
}

bool ServiceDocument::commit()
{
    if (!m_library->saveService(m_service)) {
        // L'état en mémoire reste celui que voit l'opérateur ; l'échec est dit
        // clairement, il n'est pas masqué.
        m_lastError = m_library->lastError();
        logError(kCategory, tr("Enregistrement du service impossible : %1").arg(m_lastError));
        emit changed();
        emit saveFailed(m_lastError);
        return false;
    }
    emit changed();
    return true;
}

QString ServiceDocument::undoText() const
{
    return m_undo.isEmpty() ? QString() : m_undo.constLast().description;
}

QString ServiceDocument::redoText() const
{
    return m_redo.isEmpty() ? QString() : m_redo.constLast().description;
}

bool ServiceDocument::undo()
{
    if (m_undo.isEmpty())
        return false;
    const Snapshot snapshot = m_undo.takeLast();
    Service restored = snapshot.service;
    restored.revision = m_service.revision;
    restored.status = m_service.status;  // annuler une modification ne sort pas du direct
    m_redo.append({ m_service, snapshot.description });
    m_service = restored;
    logInfo(kCategory, tr("Annulé : %1").arg(snapshot.description));
    return commit();
}

bool ServiceDocument::redo()
{
    if (m_redo.isEmpty())
        return false;
    const Snapshot snapshot = m_redo.takeLast();
    Service restored = snapshot.service;
    restored.revision = m_service.revision;
    restored.status = m_service.status;
    m_undo.append({ m_service, snapshot.description });
    m_service = restored;
    logInfo(kCategory, tr("Rétabli : %1").arg(snapshot.description));
    return commit();
}

// --- Propriétés ----------------------------------------------------------------------

bool ServiceDocument::setName(const QString &name)
{
    if (!isOpen() || name.trimmed().isEmpty())
        return fail(tr("Le nom du service est obligatoire."));
    if (m_service.name == name.trimmed())
        return true;
    remember(tr("renommer le service"));
    m_service.name = name.trimmed();
    return commit();
}

bool ServiceDocument::setDate(const QDate &date)
{
    if (!isOpen() || !date.isValid())
        return fail(tr("Date invalide."));
    if (m_service.date == date)
        return true;
    remember(tr("changer la date du service"));
    m_service.date = date;
    return commit();
}

bool ServiceDocument::setStatus(const QString &status)
{
    static const QStringList known { QStringLiteral("preparation"), QStringLiteral("live"), QStringLiteral("done") };
    if (!isOpen() || !known.contains(status))
        return fail(tr("État de service inconnu."));
    if (m_service.status == status)
        return true;
    // Le passage en direct n'est pas une modification de contenu : il ne
    // s'empile pas dans l'historique d'annulation.
    m_service.status = status;
    logInfo(kCategory, tr("État du service : %1").arg(serviceStatusLabel(status)));
    return commit();
}

bool ServiceDocument::setThemeId(const QString &themeId)
{
    if (!isOpen())
        return fail(tr("Aucun service ouvert."));
    if (m_service.themeId == themeId)
        return true;
    remember(tr("changer le thème du service"));
    m_service.themeId = themeId;
    return commit();
}

bool ServiceDocument::setNotes(const QString &notes)
{
    if (!isOpen())
        return fail(tr("Aucun service ouvert."));
    if (m_service.notes == notes)
        return true;
    remember(tr("modifier les notes du service"));
    m_service.notes = notes;
    return commit();
}

bool ServiceDocument::replaceContent(const Service &incoming, const QString &description)
{
    if (!isOpen())
        return fail(tr("Aucun service ouvert."));
    if (incoming.id != m_service.id)
        return fail(tr("Ce contenu appartient à un autre service."));
    if (incoming.name.trimmed().isEmpty())
        return fail(tr("Le nom du service est obligatoire."));
    remember(description);
    m_service.name = incoming.name.trimmed();
    m_service.date = incoming.date;
    m_service.themeId = incoming.themeId;
    m_service.notes = incoming.notes;
    m_service.items = incoming.items;
    return commit();
}

// --- Déroulé -------------------------------------------------------------------------

int ServiceDocument::addItem(const ServiceItem &item, int position)
{
    if (!isOpen()) {
        fail(tr("Aucun service ouvert."));
        return -1;
    }
    ServiceItem added = item;
    if (added.id.isEmpty() || m_service.indexOfItem(added.id) >= 0)
        regenerateIds(added);

    const int index = (position < 0 || position > m_service.items.size()) ? int(m_service.items.size()) : position;
    remember(tr("ajouter « %1 »").arg(added.title));
    m_service.items.insert(index, added);
    logInfo(kCategory, tr("Ajouté au déroulé : %1 (%2)").arg(added.title, itemKindLabel(added.kind)));
    return commit() ? index : -1;
}

int ServiceDocument::addItems(const QList<ServiceItem> &items, int position, const QString &description)
{
    if (!isOpen()) {
        fail(tr("Aucun service ouvert."));
        return -1;
    }
    if (items.isEmpty()) {
        fail(tr("Rien à ajouter."));
        return -1;
    }
    const int first = (position < 0 || position > m_service.items.size()) ? int(m_service.items.size()) : position;
    remember(description);
    int index = first;
    for (ServiceItem added : items) {
        if (added.id.isEmpty() || m_service.indexOfItem(added.id) >= 0)
            regenerateIds(added);
        m_service.items.insert(index++, added);
    }
    logInfo(kCategory, tr("Ajouté au déroulé : %1 (%n élément(s))", "", int(items.size())).arg(description));
    return commit() ? first : -1;
}

bool ServiceDocument::removeItem(int index)
{
    if (!validItem(index))
        return fail(tr("Élément introuvable dans le déroulé."));
    const QString title = m_service.items.at(index).title;
    remember(tr("supprimer « %1 »").arg(title));
    m_service.items.removeAt(index);
    logInfo(kCategory, tr("Retiré du déroulé : %1 (annulable)").arg(title));
    return commit();
}

int ServiceDocument::duplicateItem(int index)
{
    if (!validItem(index)) {
        fail(tr("Élément introuvable dans le déroulé."));
        return -1;
    }
    ServiceItem copy = m_service.items.at(index);
    regenerateIds(copy);
    remember(tr("dupliquer « %1 »").arg(copy.title));
    m_service.items.insert(index + 1, copy);
    return commit() ? index + 1 : -1;
}

bool ServiceDocument::moveItem(int from, int to)
{
    if (!validItem(from) || !validItem(to))
        return fail(tr("Déplacement impossible : position hors du déroulé."));
    if (from == to)
        return true;
    remember(tr("déplacer « %1 »").arg(m_service.items.at(from).title));
    m_service.items.move(from, to);
    return commit();
}

bool ServiceDocument::updateItem(int index, const ServiceItem &item, const QString &description)
{
    if (!validItem(index))
        return fail(tr("Élément introuvable dans le déroulé."));
    ServiceItem updated = item;
    updated.id = m_service.items.at(index).id;  // l'identité d'un élément ne change pas
    if (updated.toJson() == m_service.items.at(index).toJson())
        return true;
    remember(description.isEmpty() ? tr("modifier « %1 »").arg(updated.title) : description);
    m_service.items[index] = updated;
    return commit();
}

bool ServiceDocument::setItemHidden(int index, bool hidden)
{
    if (!validItem(index))
        return fail(tr("Élément introuvable dans le déroulé."));
    if (m_service.items.at(index).hidden == hidden)
        return true;
    remember(hidden ? tr("masquer « %1 »").arg(m_service.items.at(index).title)
                    : tr("réafficher « %1 »").arg(m_service.items.at(index).title));
    m_service.items[index].hidden = hidden;
    return commit();
}

// --- Diapositives ----------------------------------------------------------------------

int ServiceDocument::addSlide(int itemIndex, const Slide &slide, int position)
{
    if (!validItem(itemIndex)) {
        fail(tr("Élément introuvable dans le déroulé."));
        return -1;
    }
    // Lecture seule ici : l'instantané d'annulation partage les données du
    // service tant qu'on ne les modifie pas, il ne faut donc garder aucune
    // référence modifiable par-dessus remember().
    const ServiceItem &current = std::as_const(m_service).items.at(itemIndex);
    if (current.kind == QLatin1String("section")) {
        fail(tr("Une section ne contient pas de diapositive."));
        return -1;
    }
    Slide added = slide;
    added.id = newId();
    const int index = (position < 0 || position > current.slides.size()) ? int(current.slides.size()) : position;
    remember(tr("ajouter une diapositive à « %1 »").arg(current.title));
    m_service.items[itemIndex].slides.insert(index, added);
    return commit() ? index : -1;
}

bool ServiceDocument::removeSlide(int itemIndex, int slideIndex)
{
    if (!validSlide(itemIndex, slideIndex))
        return fail(tr("Diapositive introuvable."));
    remember(tr("supprimer une diapositive de « %1 »").arg(m_service.items.at(itemIndex).title));
    m_service.items[itemIndex].slides.removeAt(slideIndex);
    return commit();
}

int ServiceDocument::duplicateSlide(int itemIndex, int slideIndex)
{
    if (!validSlide(itemIndex, slideIndex)) {
        fail(tr("Diapositive introuvable."));
        return -1;
    }
    Slide copy = m_service.items.at(itemIndex).slides.at(slideIndex);
    copy.id = newId();
    remember(tr("dupliquer une diapositive de « %1 »").arg(m_service.items.at(itemIndex).title));
    m_service.items[itemIndex].slides.insert(slideIndex + 1, copy);
    return commit() ? slideIndex + 1 : -1;
}

bool ServiceDocument::moveSlide(int itemIndex, int from, int to)
{
    if (!validSlide(itemIndex, from) || !validSlide(itemIndex, to))
        return fail(tr("Déplacement impossible : diapositive introuvable."));
    if (from == to)
        return true;
    remember(tr("réordonner les diapositives de « %1 »").arg(m_service.items.at(itemIndex).title));
    m_service.items[itemIndex].slides.move(from, to);
    return commit();
}

bool ServiceDocument::updateSlide(int itemIndex, int slideIndex, const Slide &slide, const QString &description)
{
    if (!validSlide(itemIndex, slideIndex))
        return fail(tr("Diapositive introuvable."));
    Slide updated = slide;
    updated.id = m_service.items.at(itemIndex).slides.at(slideIndex).id;
    if (updated.toJson() == m_service.items.at(itemIndex).slides.at(slideIndex).toJson())
        return true;
    remember(description.isEmpty() ? tr("modifier une diapositive de « %1 »").arg(m_service.items.at(itemIndex).title)
                                   : description);
    m_service.items[itemIndex].slides[slideIndex] = updated;
    return commit();
}

} // namespace lyne
