#include "app/RichTextTools.h"

#include "content/RichText.h"

#include <QBrush>
#include <QColor>
#include <QJsonArray>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>

namespace lyne {

namespace {

RichText::Block blockOf(const QVariantMap &map)
{
    return { map.value(QStringLiteral("bold")).toBool(), map.value(QStringLiteral("italic")).toBool(),
             map.value(QStringLiteral("underline")).toBool(), map.value(QStringLiteral("color")).toString() };
}

QString colorName(const QColor &color)
{
    return color.alpha() == 255 ? color.name(QColor::HexRgb) : color.name(QColor::HexArgb);
}

bool sameColor(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty())
        return a.isEmpty() && b.isEmpty();
    return QColor(a).rgba() == QColor(b).rgba();
}

QTextCharFormat formatFor(const RichText::Run &run, const RichText::Block &block)
{
    QTextCharFormat format;
    format.setFontWeight((run.bold.isValid() ? run.bold.toBool() : block.bold) ? QFont::Bold : QFont::Normal);
    format.setFontItalic(run.italic.isValid() ? run.italic.toBool() : block.italic);
    format.setFontUnderline(run.underline.isValid() ? run.underline.toBool() : block.underline);
    const QString color = !run.color.isEmpty() ? run.color : block.color;
    if (!color.isEmpty())
        format.setForeground(QColor(color));
    return format;
}

struct Piece {
    QString text;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    QString color;
};

// Les fragments du document, dans l'ordre, avec un saut de ligne entre les paragraphes.
QList<Piece> piecesOf(QTextDocument *document)
{
    QList<Piece> pieces;
    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        if (block != document->begin())
            pieces.append({ QStringLiteral("\n"), false, false, false, {} });
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat format = fragment.charFormat();
            Piece piece;
            piece.text = fragment.text();
            piece.text.replace(QChar::LineSeparator, QLatin1Char('\n'));
            piece.bold = format.fontWeight() >= QFont::Bold;
            piece.italic = format.fontItalic();
            piece.underline = format.fontUnderline();
            if (format.foreground().style() != Qt::NoBrush)
                piece.color = colorName(format.foreground().color());
            pieces.append(piece);
        }
    }
    return pieces;
}

}  // namespace

void RichTextTools::loadDocument(QTextDocument *document, const QString &text, const QVariantList &runs, const QVariantMap &block)
{
    if (!document)
        return;
    const RichText::Block style = blockOf(block);
    QList<RichText::Run> list = RichText::fromJson(QJsonArray::fromVariantList(runs));
    if (list.isEmpty() || !RichText::matches(list, text))
        list = { RichText::Run { text, {}, {}, {}, {} } };
    document->clear();
    QTextCursor cursor(document);
    for (const RichText::Run &run : std::as_const(list))
        cursor.insertText(run.text, formatFor(run, style));
}

void RichTextTools::load(QQuickTextDocument *document, const QString &text, const QVariantList &runs, const QVariantMap &block)
{
    if (document)
        loadDocument(document->textDocument(), text, runs, block);
}

void RichTextTools::apply(QQuickTextDocument *document, int start, int end, const QString &key, const QVariant &value)
{
    if (document)
        applyDocument(document->textDocument(), start, end, key, value);
}

void RichTextTools::applyDocument(QTextDocument *doc, int start, int end, const QString &key, const QVariant &value)
{
    if (!doc)
        return;
    QTextCursor cursor(doc);
    if (start == end) {
        cursor.select(QTextCursor::Document);
    } else {
        cursor.setPosition(qMin(start, end));
        cursor.setPosition(qMax(start, end), QTextCursor::KeepAnchor);
    }
    QTextCharFormat format;
    if (key == QLatin1String("bold"))
        format.setFontWeight(value.toBool() ? QFont::Bold : QFont::Normal);
    else if (key == QLatin1String("italic"))
        format.setFontItalic(value.toBool());
    else if (key == QLatin1String("underline"))
        format.setFontUnderline(value.toBool());
    else if (key == QLatin1String("color"))
        format.setForeground(QColor(value.toString()));
    else
        return;
    cursor.mergeCharFormat(format);
}

QVariantMap RichTextTools::state(QQuickTextDocument *document, int start, int end, const QVariantMap &block) const
{
    return document ? stateOf(document->textDocument(), start, end, block) : QVariantMap();
}

QVariantMap RichTextTools::stateOf(QTextDocument *doc, int start, int end, const QVariantMap &block)
{
    if (!doc)
        return {};
    const RichText::Block style = blockOf(block);
    // Sans sélection : le caractère avant le curseur (c'est son style que prendra la frappe).
    if (start == end) {
        start = qMax(0, start - 1);
        end = start + 1;
    }
    QTextCursor cursor(doc);
    int bold = 0, italic = 0, underline = 0, count = 0;
    QString color;
    bool colorMixed = false;
    for (int position = qMin(start, end); position < qMax(start, end) && position < doc->characterCount() - 1; ++position) {
        if (doc->characterAt(position) == QChar::ParagraphSeparator)
            continue;
        cursor.setPosition(position + 1);   // le format d'une position est celui du caractère qui la précède
        const QTextCharFormat format = cursor.charFormat();
        bold += format.fontWeight() >= QFont::Bold ? 1 : 0;
        italic += format.fontItalic() ? 1 : 0;
        underline += format.fontUnderline() ? 1 : 0;
        const QString here = format.foreground().style() != Qt::NoBrush ? colorName(format.foreground().color()) : style.color;
        if (count == 0)
            color = here;
        else if (!sameColor(color, here))
            colorMixed = true;
        ++count;
    }
    const auto word = [count](int on, bool fallback) {
        if (count == 0)
            return QString::fromLatin1(fallback ? "on" : "off");
        return QString::fromLatin1(on == 0 ? "off" : (on == count ? "on" : "mixed"));
    };
    return {
        { QStringLiteral("bold"), word(bold, style.bold) },
        { QStringLiteral("italic"), word(italic, style.italic) },
        { QStringLiteral("underline"), word(underline, style.underline) },
        { QStringLiteral("color"), colorMixed ? QString() : color },
        { QStringLiteral("colorMixed"), colorMixed },
        { QStringLiteral("selected"), count },
    };
}

QVariantMap RichTextTools::readDocument(QTextDocument *document, const QVariantMap &block)
{
    if (!document)
        return {};
    const RichText::Block style = blockOf(block);
    QString text;
    QList<RichText::Run> runs;
    for (const Piece &piece : piecesOf(document)) {
        text += piece.text;
        RichText::Run run;
        run.text = piece.text;
        // Un saut de ligne n'a pas de style propre.
        if (piece.text != QLatin1String("\n")) {
            if (piece.bold != style.bold)
                run.bold = piece.bold;
            if (piece.italic != style.italic)
                run.italic = piece.italic;
            if (piece.underline != style.underline)
                run.underline = piece.underline;
            if (!piece.color.isEmpty() && !sameColor(piece.color, style.color))
                run.color = piece.color;
        }
        runs.append(run);
    }
    return {
        { QStringLiteral("text"), text },
        { QStringLiteral("runs"), RichText::toJson(RichText::normalized(runs)).toVariantList() },
    };
}

QVariantMap RichTextTools::read(QQuickTextDocument *document, const QVariantMap &block) const
{
    return document ? readDocument(document->textDocument(), block) : QVariantMap();
}

}  // namespace lyne
