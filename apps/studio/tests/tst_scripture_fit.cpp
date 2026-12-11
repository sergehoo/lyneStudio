// Découpage des passages bibliques à la taille réelle du texte : chaque diapositive tient à la taille du thème,
// sans que le rendu ait à réduire le texte ; la mesure est comparée au Text de QML lui-même.

#include "content/BuiltinThemes.h"
#include "content/SlideBuilder.h"
#include "presentation/SlideResolver.h"
#include "presentation/TextFit.h"

#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickItem>
#include <QtTest>

using namespace lyne;

namespace {

// Des versets inventés, de longueurs très différentes, comme dans un vrai chapitre.
QList<BibleVerse> unevenVerses()
{
    const QStringList words { "matin", "lumière", "chemin", "veilleur", "porte", "aube", "puits", "berger", "brebis", "source",
                              "montagne", "rivière", "moisson", "semeur", "récolte", "étoile", "nuage", "pierre", "sentier", "village" };
    QList<BibleVerse> verses;
    for (int verse = 1; verse <= 40; ++verse) {
        const int length = verse == 17 ? 260 : 4 + (verse * 37) % 22;   // le verset 17 ne tient jamais seul
        QStringList text;
        for (int w = 0; w < length; ++w) {
            QString word = words.at((verse * 7 + w * 13) % words.size());
            if (w == 0)
                word[0] = word.at(0).toUpper();
            text << word + ((w + 1) % 11 == 0 ? QStringLiteral(",") : ((w + 1) % 23 == 0 ? QStringLiteral(".") : QString()));
        }
        verses.append({ 43, 5, verse, text.join(' ') + '.' });
    }
    return verses;
}

QString bodyText(const Slide &slide)
{
    for (const QJsonValue &value : slide.content.value("objects").toArray()) {
        if (value.toObject().value("role").toString() == QLatin1String("body"))
            return value.toObject().value("text").toString();
    }
    return {};
}

QJsonObject themeWithBodySize(int size)
{
    QJsonObject style = fallbackThemeStyle();
    QJsonObject text = style.value("text").toObject();
    QJsonObject body = text.value("body").toObject();
    body.insert("size", size);
    text.insert("body", body);
    style.insert("text", text);
    return style;
}

} // namespace

class ScriptureFitTest : public QObject
{
    Q_OBJECT

private slots:
    void piecesAreBalancedAndCutAtTheEndOfASentence()
    {
        const QString text = "Une première phrase inventée, assez longue pour occuper la place. "
                             "Une deuxième phrase la suit, avec une virgule au milieu ; puis une troisième, plus courte. "
                             "Enfin la dernière ferme la marche, et ajoute encore quelques mots pour finir.";
        const auto fits = [](const QString &piece) { return piece.size() <= 120; };
        const QStringList pieces = SlideBuilder::splitToFit(text, "16 ", fits);
        QCOMPARE(pieces.size(), 3);
        QCOMPARE(pieces.join(' '), text);                                        // rien de perdu, rien d'ajouté
        QVERIFY(fits("16 " + pieces.at(0)));
        for (const QString &piece : pieces)
            QVERIFY2(fits(piece), qPrintable(piece));
        QVERIFY(pieces.at(0).endsWith('.') || pieces.at(0).endsWith(';') || pieces.at(0).endsWith(','));
        // Équilibré : pas de dernier morceau de trois mots.
        int shortest = INT_MAX, longest = 0;
        for (const QString &piece : pieces) {
            shortest = qMin(shortest, int(piece.size()));
            longest = qMax(longest, int(piece.size()));
        }
        QVERIFY2(shortest * 2 >= longest, qPrintable(pieces.join(" | ")));
        QCOMPARE(SlideBuilder::splitToFit("Court.", "1 ", fits), QStringList { "Court." });
    }

    void aLongRangeFillsEachSlideAtTheThemeSizeAndNeverOverflows()
    {
        const QList<BibleVerse> verses = unevenVerses();
        BibleTranslation translation;
        translation.abbreviation = "ESF";
        const QJsonObject style = fallbackThemeStyle();
        SlideBuilder::Options options;
        options.versesPerSlide = 4;
        options.fits = TextFit::scriptureFitter(style, options);
        QVERIFY(options.fits);
        const TextFit::Frame frame = TextFit::scriptureFrame(style, options);
        QCOMPARE(frame.size, 78);
        QVERIFY(frame.box.width() > 1000 && frame.box.height() > 500);

        const QList<Slide> slides = SlideBuilder::scriptureSlides(translation, verses, options);
        QCOMPARE(TextFit::overflowingSlides(slides, style), 0);                 // aucune diapositive réduite

        // Tout le texte, dans l'ordre, une seule fois ; jamais plus de quatre versets par diapositive.
        QStringList rebuilt;
        int pieces = 0;
        for (const Slide &slide : slides) {
            const QString body = bodyText(slide);
            QVERIFY(TextFit::fits(frame, body));
            const int numbers = int(body.count(QRegularExpression("(^| )\\d+ [A-Z]")));
            QVERIFY2(numbers <= 4, qPrintable(slide.label));
            if (slide.label.contains('/'))
                ++pieces;
            rebuilt << body;
        }
        QString expected;
        for (const BibleVerse &verse : verses)
            expected += QString::number(verse.verse) + ' ' + verse.text + ' ';
        QCOMPARE(rebuilt.join(' ').simplified(), expected.simplified());
        QVERIFY2(pieces >= 2, "le verset 17, trop long, est découpé en morceaux numérotés");
        QVERIFY(slides.size() < verses.size());                                 // les versets courts se partagent une diapositive

        // Un thème au texte plus gros donne plus de diapositives, qui tiennent toutes elles aussi.
        const QJsonObject big = themeWithBodySize(120);
        SlideBuilder::Options bigOptions = options;
        bigOptions.fits = TextFit::scriptureFitter(big, options);
        const QList<Slide> bigSlides = SlideBuilder::scriptureSlides(translation, verses, bigOptions);
        QVERIFY(bigSlides.size() > slides.size());
        QCOMPARE(TextFit::overflowingSlides(bigSlides, big), 0);

        // Le même passage découpé à la longueur (ancienne règle) déborde avec ce thème : c'est ce qui est corrigé.
        SlideBuilder::Options byLength = options;
        byLength.fits = {};
        QVERIFY(TextFit::overflowingSlides(SlideBuilder::scriptureSlides(translation, verses, byLength), big) > 0);
    }

    void theMeasureAgreesWithTheTextQmlDraws()
    {
        // Le Text de SlideLayer.qml réduit un texte trop long (fontSizeMode: Text.Fit). Ce qu'on dit « tenir »
        // doit s'afficher à la taille du thème ; ce qu'on dit déborder doit être réduit.
        QQmlEngine engine;
        QQmlComponent component(&engine);
        component.setData(R"(
            import QtQuick
            Text {
                wrapMode: Text.WordWrap
                fontSizeMode: Text.Fit
                minimumPixelSize: 18
                textFormat: Text.PlainText
                readonly property int usedSize: fontInfo.pixelSize
            })", QUrl::fromLocalFile(QDir::temp().filePath("lyne-fit.qml")));
        QTRY_VERIFY2(!component.isLoading(), "chargement du composant");
        std::unique_ptr<QObject> object(component.create());
        QVERIFY2(object, qPrintable(component.errorString()));
        auto *text = qobject_cast<QQuickItem *>(object.get());

        BibleTranslation translation;
        translation.abbreviation = "ESF";
        for (const int size : { 78, 120 }) {
            const QJsonObject style = themeWithBodySize(size);
            SlideBuilder::Options options;
            options.versesPerSlide = 6;
            options.fits = TextFit::scriptureFitter(style, options);
            const TextFit::Frame frame = TextFit::scriptureFrame(style, options);
            text->setWidth(frame.box.width());
            text->setHeight(frame.box.height());
            text->setProperty("font", frame.font);
            text->setProperty("lineHeight", frame.lineHeight);

            const QList<Slide> slides = SlideBuilder::scriptureSlides(translation, unevenVerses(), options);
            for (const Slide &slide : slides) {
                text->setProperty("text", bodyText(slide));
                QCOMPARE(text->property("usedSize").toInt(), size);             // affiché à la taille du thème
            }
            // Une diapositive pleine, plus le verset suivant : le rendu le réduirait, la mesure le refuse.
            const QString crowded = bodyText(slides.at(0)) + ' ' + bodyText(slides.at(1)) + ' ' + bodyText(slides.at(2));
            QVERIFY(!TextFit::fits(frame, crowded));
            text->setProperty("text", crowded);
            QVERIFY(text->property("usedSize").toInt() < size);
        }
    }
};

QTEST_MAIN(ScriptureFitTest)
#include "tst_scripture_fit.moc"
