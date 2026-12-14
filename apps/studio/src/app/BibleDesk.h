#pragma once

#include "content/Bible.h"
#include "content/BibleSearch.h"
#include "content/SlideBuilder.h"

#include <QObject>
#include <QSize>

#include <functional>
#include <QStringList>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

namespace lyne {

class Library;
class LiveSession;
class StudioController;

// L'espace Bible de la régie : on y tape une référence ou des mots, on parcourt
// livre → chapitre → verset, on compare les traductions installées, on voit les
// diapositives telles qu'elles seront, puis on ajoute au déroulé ou on envoie à
// l'antenne en un geste.
//
// Une référence comprise (« Jn 3 16 », « John 3:16-4:2 ») est lue dans la base
// tout de suite ; tout autre texte est cherché par mots dans les traductions,
// hors du fil de l'interface. Rien ne sort du poste, et aucun texte biblique
// n'est fourni par Lyne : seules les traductions importées par l'organisation,
// avec les droits qu'elle a déclarés, sont lues.
class BibleDesk : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString translationId READ translationId WRITE setTranslationId NOTIFY translationChanged)
    // Fiche de la traduction choisie : nom, sigle, langue, droits déclarés, source, licence, nombre de versets.
    Q_PROPERTY(QVariantMap translation READ translationInfo NOTIFY translationChanged)
    // Livres présents dans la traduction : { number, name, chapters }.
    Q_PROPERTY(QVariantList books READ books NOTIFY translationChanged)
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY queryChanged)
    // « empty », « passage », « book », « search » ou « error ».
    Q_PROPERTY(QString mode READ mode NOTIFY resultChanged)
    Q_PROPERTY(QString error READ error NOTIFY resultChanged)
    Q_PROPERTY(QVariantMap passage READ passage NOTIFY resultChanged)
    Q_PROPERTY(QVariantList comparison READ comparison NOTIFY resultChanged)
    Q_PROPERTY(QVariantList previewSlides READ previewSlides NOTIFY resultChanged)
    Q_PROPERTY(QVariantList results READ results NOTIFY searchChanged)
    Q_PROPERTY(int resultTotal READ resultTotal NOTIFY searchChanged)
    Q_PROPERTY(bool searching READ isSearching NOTIFY searchChanged)
    Q_PROPERTY(int searchMs READ searchMs NOTIFY searchChanged)
    // Chercher dans toutes les traductions installées, ou seulement dans celle qui est choisie.
    Q_PROPERTY(bool searchEverywhere READ searchEverywhere WRITE setSearchEverywhere NOTIFY optionsChanged)
    Q_PROPERTY(QStringList compareIds READ compareIds WRITE setCompareIds NOTIFY resultChanged)
    Q_PROPERTY(QVariantMap options READ options NOTIFY optionsChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY shelvesChanged)
    Q_PROPERTY(QVariantList favorites READ favorites NOTIFY shelvesChanged)
    Q_PROPERTY(bool favorite READ isFavorite NOTIFY shelvesChanged)
    // Lisibilité du passage affiché : taille du texte sur la scène et sur l'écran de l'Assemblée.
    Q_PROPERTY(QVariantMap readability READ readability NOTIFY resultChanged)
    // Passage du déroulé repris pour être modifié : { itemId, title } ; vide sinon.
    Q_PROPERTY(QVariantMap editing READ editing NOTIFY editingChanged)

public:
    BibleDesk(Library *library, StudioController *studio, LiveSession *live, QObject *parent = nullptr);

    QString translationId() const { return m_translationId; }
    void setTranslationId(const QString &id);
    QVariantMap translationInfo() const;
    QVariantList books() const;

    QString query() const { return m_query; }
    void setQuery(const QString &text);
    QString mode() const { return m_mode; }
    QString error() const { return m_error; }
    QVariantMap passage() const { return m_passageMap; }
    QVariantList comparison() const { return m_comparison; }
    QVariantList previewSlides() const;

    QVariantList results() const { return m_results; }
    int resultTotal() const { return m_resultTotal; }
    bool isSearching() const { return m_searching; }
    int searchMs() const { return m_searchMs; }
    bool searchEverywhere() const { return m_searchEverywhere; }
    void setSearchEverywhere(bool everywhere);

    QStringList compareIds() const { return m_compareIds; }
    void setCompareIds(const QStringList &ids);
    Q_INVOKABLE void toggleCompare(const QString &translationId);

    QVariantMap options() const;
    Q_INVOKABLE void setOption(const QString &key, const QVariant &value);

    // --- Parcours livre → chapitre → verset --------------------------------------------------
    Q_INVOKABLE QVariantList chapterSizes(int book) const;                 // nombre de versets de chaque chapitre
    Q_INVOKABLE QVariantList chapterVerses(int book, int chapter) const;   // { verse, text, reference }
    Q_INVOKABLE QString referenceOf(int book, int chapter, int verseFrom = 0, int verseTo = 0) const;

    // --- Navigation ------------------------------------------------------------------------------
    Q_INVOKABLE void open(const QString &reference) { setQuery(reference); }
    // Bloc de versets précédent (−1) ou suivant (+1), de la même taille que le passage affiché.
    Q_INVOKABLE void step(int direction);
    Q_INVOKABLE void stepChapter(int direction);
    // Allonge (+1) ou raccourcit (−1) le passage affiché d'un verset.
    Q_INVOKABLE void extend(int verses);

    // --- Vers le déroulé et l'antenne ---------------------------------------------------------
    // { ok, index, message } ; l'élément est placé après l'élément sélectionné.
    Q_INVOKABLE QVariantMap addToRundown();
    // Ajoute le passage juste après l'élément à l'antenne et l'y envoie : un seul geste.
    Q_INVOKABLE QVariantMap sendLive();
    // Un clic sur un verset de la lecture : la diapositive qui le porte passe à l'antenne. Le passage affiché va
    // au déroulé au premier clic seulement (juste après ce qui est à l'antenne) ; les clics suivants se déplacent
    // dans ce même élément. Un verset hors du passage affiché ouvre son chapitre. { ok, index, slide, message }
    Q_INVOKABLE QVariantMap sendVerseLive(int chapter, int verse);
    // Où vont les envois à l'antenne : « full » (le passage devient la base, plein écran) ou « band » (en bandeau
    // par-dessus la base, qui reste : caméra, vidéo, fond). Gardé d'une séance à l'autre.
    Q_PROPERTY(QString liveTarget READ liveTarget WRITE setLiveTarget NOTIFY liveTargetChanged)
    QString liveTarget() const { return m_liveTarget; }
    void setLiveTarget(const QString &target);
    // Le verset à l'antenne, s'il appartient au passage affiché : { chapter, verse, toChapter, toVerse } ou vide.
    Q_PROPERTY(QVariantMap liveVerses READ liveVerses NOTIFY liveVersesChanged)
    QVariantMap liveVerses() const;

    // --- Reprendre un passage du déroulé ---------------------------------------------------------
    // Rouvre ici le passage d'un élément avec sa traduction, sa référence et ses options (thème compris).
    // Les réglages faits pendant la reprise ne valent que pour lui. { ok, message }
    Q_INVOKABLE QVariantMap editItem(int index);
    // Remplace l'élément repris par le passage affiché, en une étape à annuler ; fin de la reprise.
    Q_INVOKABLE QVariantMap applyEdit();
    Q_INVOKABLE void cancelEdit();
    QVariantMap editing() const;

    // L'écran où passe l'Assemblée, pour dire à quelle taille réelle le texte sera vu.
    struct OutputScreen {
        QString name;
        QSize pixels;
    };
    void setOutputProbe(std::function<OutputScreen()> probe) { m_outputProbe = std::move(probe); }
    QVariantMap readability() const;

    // --- Historique et favoris ------------------------------------------------------------------
    QVariantList history() const { return m_history; }
    QVariantList favorites() const { return m_favorites; }
    bool isFavorite() const;
    Q_INVOKABLE void toggleFavorite();
    Q_INVOKABLE void removeFavorite(const QString &reference);
    Q_INVOKABLE void clearHistory();

    // Versets d'un passage dans une traduction, dans l'ordre demandé.
    static QList<BibleVerse> versesOf(const Library *library, const QString &translationId, const BiblePassage &passage);

    static constexpr int kHistorySize = 30;
    static constexpr int kResultLimit = 200;

signals:
    void liveVersesChanged();
    void liveTargetChanged();
    void translationChanged();
    void queryChanged();
    void resultChanged();
    void searchChanged();
    void optionsChanged();
    void shelvesChanged();
    void editingChanged();

private:
    void refresh();
    void startSearch();
    void onSearchFinished(int request, const QList<BibleHit> &hits, int total, int elapsedMs);
    void onLibraryChanged();
    void buildPassage(const BiblePassage &passage, const QList<BibleVerse> &verses);
    QVariantMap verseMap(const BibleVerse &verse, const BibleTranslation &translation) const;
    SlideBuilder::Options layout() const;
    ServiceItem currentItem() const;
    // L'élément du déroulé qui porte déjà le passage affiché (même traduction, référence et mise en page), l'élément
    // à l'antenne d'abord ; −1 s'il n'y en a pas.
    int readingItemIndex(const ServiceItem &built) const;
    void remember(const QString &reference);
    void loadShelves();
    void saveShelves();
    QString reference() const { return m_passageMap.value(QStringLiteral("reference")).toString(); }

    Library *m_library = nullptr;
    StudioController *m_studio = nullptr;
    LiveSession *m_live = nullptr;
    BibleSearch *m_search = nullptr;
    QTimer m_typing;   // la recherche par mots attend que la frappe se pose

    QString m_translationId;
    BibleTranslation m_translation;
    QString m_query;
    QString m_mode = QStringLiteral("empty");
    QString m_liveTarget = QStringLiteral("full");
    QString m_error;
    BiblePassage m_passage;
    QList<BibleVerse> m_verses;
    QVariantMap m_passageMap;
    QVariantList m_comparison;
    QStringList m_compareIds;
    mutable QVariantList m_preview;
    mutable bool m_previewReady = false;

    QVariantList m_results;
    int m_resultTotal = 0;
    bool m_searching = false;
    int m_searchMs = 0;
    int m_request = 0;
    bool m_searchEverywhere = false;

    QVariantMap m_options;
    QString m_editingId;              // élément repris
    QString m_editingTitle;
    QVariantMap m_savedOptions;       // réglages d'avant la reprise, rendus à la fin
    std::function<OutputScreen()> m_outputProbe;
    QVariantList m_history;
    QVariantList m_favorites;
};

} // namespace lyne
