#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>

class QQuickTextDocument;
class QTextDocument;

namespace lyne {

// L'éditeur de texte de l'inspecteur (un TextArea en texte enrichi) : il montre le texte tel qu'il est mis en
// forme, et la mise en forme se pose sur la sélection seulement. Ce singleton QML (« RichText ») passe du
// modèle (texte, morceaux, style du bloc : voir content/RichText) au document du TextArea, et inversement.
class RichTextTools : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    // Remplit le document : chaque morceau avec son style effectif (le sien, sinon celui du bloc).
    // `block` : { bold, italic, underline, color }.
    Q_INVOKABLE void load(QQuickTextDocument *document, const QString &text, const QVariantList &runs, const QVariantMap &block);
    // Pose un attribut (bold, italic, underline, color) sur [start, end[ ; tout le texte si start == end.
    Q_INVOKABLE void apply(QQuickTextDocument *document, int start, int end, const QString &key, const QVariant &value);
    // État de la sélection [start, end[ (ou du caractère avant le curseur) : bold, italic, underline valent
    // « on », « off » ou « mixed » ; color, la couleur commune (« » si elle varie ou suit le bloc).
    Q_INVOKABLE QVariantMap state(QQuickTextDocument *document, int start, int end, const QVariantMap &block) const;
    // Le texte brut et ses morceaux (écarts au style du bloc), prêts à enregistrer : { text, runs }.
    Q_INVOKABLE QVariantMap read(QQuickTextDocument *document, const QVariantMap &block) const;

    // Mêmes opérations sur un QTextDocument (essais).
    static void loadDocument(QTextDocument *document, const QString &text, const QVariantList &runs, const QVariantMap &block);
    static QVariantMap readDocument(QTextDocument *document, const QVariantMap &block);
    static void applyDocument(QTextDocument *document, int start, int end, const QString &key, const QVariant &value);
    static QVariantMap stateOf(QTextDocument *document, int start, int end, const QVariantMap &block);
};

}  // namespace lyne
