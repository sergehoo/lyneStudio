#include "content/RichText.h"

#include <QColor>
#include <QJsonObject>

namespace lyne::RichText {

namespace {

QVariant flag(const QJsonObject &object, const char *key)
{
    const QJsonValue value = object.value(QLatin1String(key));
    return value.isBool() ? QVariant(value.toBool()) : QVariant();
}

bool effective(const QVariant &own, bool block)
{
    return own.isValid() ? own.toBool() : block;
}

// Une seule écriture par couleur : « #rrggbb » si elle est opaque, « #aarrggbb » sinon.
QString canonical(const QString &color)
{
    const QColor parsed(color);
    if (!parsed.isValid())
        return {};
    return parsed.alpha() == 255 ? parsed.name(QColor::HexRgb) : parsed.name(QColor::HexArgb);
}

QString escaped(const QString &text)
{
    QString html = text.toHtmlEscaped();
    html.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
    return html;
}

}  // namespace

bool Run::sameStyle(const Run &other) const
{
    return bold == other.bold && italic == other.italic && underline == other.underline && color == other.color;
}

bool hasStyle(const Run &run)
{
    return run.bold.isValid() || run.italic.isValid() || run.underline.isValid() || !run.color.isEmpty();
}

QList<Run> fromJson(const QJsonArray &array)
{
    QList<Run> runs;
    for (const QJsonValue &value : array) {
        const QJsonObject object = value.toObject();
        Run run;
        run.text = object.value(QStringLiteral("text")).toString();
        run.bold = flag(object, "bold");
        run.italic = flag(object, "italic");
        run.underline = flag(object, "underline");
        run.color = canonical(object.value(QStringLiteral("color")).toString());
        runs.append(run);
    }
    return runs;
}

QJsonArray toJson(const QList<Run> &runs)
{
    QJsonArray array;
    for (const Run &run : runs) {
        QJsonObject object { { QStringLiteral("text"), run.text } };
        if (run.bold.isValid())
            object.insert(QStringLiteral("bold"), run.bold.toBool());
        if (run.italic.isValid())
            object.insert(QStringLiteral("italic"), run.italic.toBool());
        if (run.underline.isValid())
            object.insert(QStringLiteral("underline"), run.underline.toBool());
        if (!run.color.isEmpty())
            object.insert(QStringLiteral("color"), run.color);
        array.append(object);
    }
    return array;
}

bool matches(const QList<Run> &runs, const QString &text)
{
    QString joined;
    for (const Run &run : runs)
        joined += run.text;
    return joined == text;
}

QList<Run> normalized(const QList<Run> &runs)
{
    QList<Run> merged;
    for (const Run &run : runs) {
        if (run.text.isEmpty())
            continue;
        if (!merged.isEmpty() && merged.constLast().sameStyle(run))
            merged.last().text += run.text;
        else
            merged.append(run);
    }
    // Rien ne diffère du bloc : pas de morceaux du tout.
    if (std::none_of(merged.cbegin(), merged.cend(), [](const Run &run) { return hasStyle(run); }))
        return {};
    return merged;
}

QList<Run> apply(const QString &text, const QList<Run> &runs, int start, int end, const QString &key, const QVariant &value)
{
    start = qBound(0, start, int(text.size()));
    end = qBound(start, end, int(text.size()));
    // Sans morceaux (ou morceaux périmés) : un seul, sans style, qui couvre tout le texte.
    QList<Run> source = matches(runs, text) && !runs.isEmpty() ? runs : QList<Run> { Run { text, {}, {}, {}, {} } };
    QList<Run> result;
    int position = 0;
    for (const Run &run : std::as_const(source)) {
        const int runStart = position;
        const int runEnd = position + int(run.text.size());
        position = runEnd;
        // Trois parts au plus : avant, dans la sélection, après.
        const int cuts[4] = { runStart, qBound(runStart, start, runEnd), qBound(runStart, end, runEnd), runEnd };
        for (int part = 0; part < 3; ++part) {
            if (cuts[part + 1] <= cuts[part])
                continue;
            Run piece = run;
            piece.text = text.mid(cuts[part], cuts[part + 1] - cuts[part]);
            if (part == 1) {
                if (key == QLatin1String("bold"))
                    piece.bold = value;
                else if (key == QLatin1String("italic"))
                    piece.italic = value;
                else if (key == QLatin1String("underline"))
                    piece.underline = value;
                else if (key == QLatin1String("color"))
                    piece.color = canonical(value.toString());
            }
            result.append(piece);
        }
    }
    return normalized(result);
}

QList<Run> strip(const QList<Run> &runs, const QString &key)
{
    QList<Run> result = runs;
    for (Run &run : result) {
        if (key == QLatin1String("bold"))
            run.bold = {};
        else if (key == QLatin1String("italic"))
            run.italic = {};
        else if (key == QLatin1String("underline"))
            run.underline = {};
        else if (key == QLatin1String("color"))
            run.color.clear();
    }
    return normalized(result);
}

QString styled(const QList<Run> &runs, const Block &block, bool colors)
{
    QString html;
    for (const Run &run : runs) {
        QString piece = escaped(run.text);
        if (effective(run.underline, block.underline))
            piece = QStringLiteral("<u>%1</u>").arg(piece);
        if (effective(run.italic, block.italic))
            piece = QStringLiteral("<i>%1</i>").arg(piece);
        if (effective(run.bold, block.bold))
            piece = QStringLiteral("<b>%1</b>").arg(piece);
        if (colors && !run.color.isEmpty())
            piece = QStringLiteral("<font color=\"%1\">%2</font>").arg(run.color.toHtmlEscaped(), piece);
        html += piece;
    }
    return html;
}

int baseWeight(int blockWeight)
{
    return blockWeight >= 700 ? 400 : blockWeight;
}

}  // namespace lyne::RichText
