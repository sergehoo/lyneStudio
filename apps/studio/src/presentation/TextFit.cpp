#include "presentation/TextFit.h"

#include "presentation/SlideResolver.h"

#include <QFontMetricsF>
#include <QGuiApplication>
#include <QTextLayout>
#include <QTextOption>

namespace lyne::TextFit {

namespace {

// Marge de sécurité : arrondis du rendu, lissage, police de repli un rien plus haute.
constexpr double kSafety = 0.97;

QVariantMap bodyOf(const QVariantMap &resolved)
{
    for (const QVariant &value : resolved.value(QStringLiteral("objects")).toList()) {
        const QVariantMap object = value.toMap();
        if (object.value(QStringLiteral("type")).toString() == QLatin1String("text")
            && object.value(QStringLiteral("role")).toString() == QLatin1String("body"))
            return object;
    }
    return {};
}

}  // namespace

Frame frameOf(const QVariantMap &object)
{
    Frame frame;
    frame.font = QGuiApplication::font();
    const QString family = object.value(QStringLiteral("font")).toString();
    if (!family.isEmpty())
        frame.font.setFamily(family);
    frame.size = qMax(8, object.value(QStringLiteral("size")).toInt());
    frame.font.setPixelSize(frame.size);
    frame.font.setWeight(QFont::Weight(qBound(100, object.value(QStringLiteral("weight"), 600).toInt(), 900)));
    frame.font.setItalic(object.value(QStringLiteral("italic")).toBool());
    if (object.value(QStringLiteral("uppercase")).toBool())
        frame.font.setCapitalization(QFont::AllUppercase);
    const double spacing = object.value(QStringLiteral("letterSpacing")).toDouble();
    if (spacing > 0)
        frame.font.setLetterSpacing(QFont::AbsoluteSpacing, spacing);
    frame.lineHeight = object.value(QStringLiteral("lineHeight"), 1.2).toDouble();
    frame.box = QSizeF(object.value(QStringLiteral("w")).toDouble() * 1920.0, object.value(QStringLiteral("h")).toDouble() * 1080.0);
    frame.valid = frame.box.width() > 1 && frame.box.height() > 1;
    return frame;
}

double textHeight(const Frame &frame, const QString &text)
{
    // Comme le Text de QML : chaque saut de ligne ouvre une ligne, chaque ligne a la hauteur de la police
    // multipliée par l'interligne, et le retour à la ligne se fait entre les mots.
    QTextOption option;
    option.setWrapMode(QTextOption::WordWrap);
    double height = 0;
    for (const QString &paragraph : text.split(QLatin1Char('\n'))) {
        QTextLayout layout(paragraph, frame.font);
        layout.setTextOption(option);
        layout.beginLayout();
        for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(frame.box.width());
            if (line.naturalTextWidth() > frame.box.width() + 0.5)
                return -1;   // un mot plus large que la boîte : le rendu devrait réduire
            height += line.height() * frame.lineHeight;
        }
        layout.endLayout();
    }
    return height;
}

bool fits(const Frame &frame, const QString &text)
{
    if (!frame.valid)
        return true;   // rien à mesurer : on s'en remet au découpage par longueur
    const double height = textHeight(frame, text);
    return height >= 0 && height <= frame.box.height() * kSafety;
}

Frame scriptureFrame(const QJsonObject &themeStyle, const SlideBuilder::Options &options)
{
    // Une diapositive témoin, construite comme les vraies, puis résolue avec le thème : la boîte et le style
    // du corps sont exactement ceux que la sortie utilisera.
    BibleTranslation probe;
    probe.abbreviation = QStringLiteral("X");
    SlideBuilder::Options plain = options;
    plain.fits = {};
    const QList<Slide> slides = SlideBuilder::scriptureSlides(probe, { BibleVerse { 43, 1, 1, QStringLiteral("x") } }, plain);
    if (slides.isEmpty())
        return {};
    return frameOf(bodyOf(SlideResolver::resolve(slides.constFirst(), themeStyle)));
}

std::function<bool(const QString &)> scriptureFitter(const QJsonObject &themeStyle, const SlideBuilder::Options &options)
{
    const Frame frame = scriptureFrame(themeStyle, options);
    if (!frame.valid)
        return {};
    return [frame](const QString &text) { return fits(frame, text); };
}

int overflowingSlides(const QList<Slide> &slides, const QJsonObject &themeStyle)
{
    int count = 0;
    for (const Slide &slide : slides) {
        const QVariantMap body = bodyOf(SlideResolver::resolve(slide, themeStyle));
        if (!body.isEmpty() && !fits(frameOf(body), body.value(QStringLiteral("text")).toString()))
            ++count;
    }
    return count;
}

}  // namespace lyne::TextFit
