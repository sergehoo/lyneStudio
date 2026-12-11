// Mise en forme d'une partie d'un texte : morceaux, sélection, style du bloc, rendu stylé, éditeur de l'inspecteur.

#include "app/RichTextTools.h"
#include "content/RichText.h"
#include "presentation/SlideResolver.h"

#include <QJsonArray>
#include <QTextDocument>
#include <QtTest>

using namespace lyne;
using namespace lyne::RichText;

class RichTextTest : public QObject
{
    Q_OBJECT

private slots:
    void aSelectionAloneChangesAndTheRestOfTheBlockStays()
    {
        const QString text = QStringLiteral("Jésus est la lumière du monde");
        // « la lumière » en gras : trois morceaux, seul celui du milieu change.
        QList<Run> runs = apply(text, {}, 10, 20, QStringLiteral("bold"), true);
        QCOMPARE(runs.size(), 3);
        QVERIFY(matches(runs, text));
        QCOMPARE(runs.at(1).text, QString("la lumière"));
        QCOMPARE(runs.at(1).bold, QVariant(true));
        QVERIFY(!runs.at(0).bold.isValid() && !runs.at(2).bold.isValid());
        // Une couleur sur « lumière du » : le chevauchement se découpe juste.
        runs = apply(text, runs, 13, 23, QStringLiteral("color"), QStringLiteral("#80f2a31b"));
        QStringList pieces;
        for (const Run &run : runs)
            pieces << run.text + (run.bold.isValid() ? "+b" : "") + (run.color.isEmpty() ? "" : "+c");
        QCOMPARE(pieces, QStringList({ "Jésus est ", "la +b", "lumière+b+c", " du+c", " monde" }));
        // Retirer le gras partout (mise en forme sans sélection) : la couleur reste.
        runs = strip(runs, QStringLiteral("bold"));
        QCOMPARE(runs.size(), 3);
        QCOMPARE(runs.at(1).text, QString("lumière du"));
        // Plus rien de mixte : plus de morceaux du tout.
        QVERIFY(strip(runs, QStringLiteral("color")).isEmpty());
        QCOMPARE(fromJson(toJson(runs)), runs);
    }

    void theStyledTextFollowsTheBlockAndEscapesTheText()
    {
        QList<Run> runs { Run { "a < b ", {}, {}, {}, {} }, Run { "fort", true, {}, {}, "#ff0000" }, Run { "\nsuite", {}, {}, true, {} } };
        // Bloc normal : seul « fort » est gras, rouge ; « suite » est souligné ; le texte reste du texte.
        QCOMPARE(styled(runs, Block {}), QString("a &lt; b <font color=\"#ff0000\"><b>fort</b></font><u><br>suite</u>"));
        // Bloc gras : tout est gras sauf ce qui dit le contraire.
        runs[0].bold = false;
        QCOMPARE(styled(runs, Block { true, false, false, {} }, false), QString("a &lt; b <b>fort</b><b><u><br>suite</u></b>"));
        QCOMPARE(baseWeight(700), 400);
        QCOMPARE(baseWeight(600), 600);
    }

    void theResolverRendersRunsOnlyWhenTheyMatchTheText()
    {
        const QString text = QStringLiteral("Bienvenue à tous");
        const QJsonArray runs = toJson(apply(text, {}, 0, 9, QStringLiteral("italic"), true));
        Slide slide;
        slide.id = "s";
        slide.content = { { "layout", "lyrics" }, { "objects", QJsonArray {
            QJsonObject { { "id", "t" }, { "type", "text" }, { "role", "body" }, { "text", text }, { "runs", runs }, { "underline", true } } } } };
        QVariantMap object = SlideResolver::resolve(slide, {}).value("objects").toList().constFirst().toMap();
        QCOMPARE(object.value("richText").toString(), QString("<i><u>Bienvenue</u></i><u> à tous</u>"));
        QVERIFY(object.value("underline").toBool());
        QCOMPARE(object.value("text").toString(), text);
        // Texte retouché ailleurs sans ses morceaux : affiché avec le style du bloc, rien d'inventé.
        QJsonObject stale = slide.content.value("objects").toArray().at(0).toObject();
        stale.insert("text", "Bonjour");
        slide.content.insert("objects", QJsonArray { stale });
        object = SlideResolver::resolve(slide, {}).value("objects").toList().constFirst().toMap();
        QVERIFY(!object.contains("richText"));
    }

    void theInspectorEditorShowsAndReturnsTheSameRuns()
    {
        const QString text = QStringLiteral("Première ligne\nSeconde ligne");
        const QVariantMap block { { "bold", false }, { "color", "#ffffff" } };
        QList<Run> runs = apply(text, {}, 0, 8, QStringLiteral("bold"), true);
        runs = apply(text, runs, 15, 22, QStringLiteral("color"), QStringLiteral("#ff2e86ab"));
        QTextDocument document;
        RichTextTools::loadDocument(&document, text, toJson(runs).toVariantList(), block);
        QCOMPARE(document.toPlainText(), text);
        const QVariantMap back = RichTextTools::readDocument(&document, block);
        QCOMPARE(back.value("text").toString(), text);
        QCOMPARE(fromJson(QJsonArray::fromVariantList(back.value("runs").toList())), runs);
        // Le même document lu avec un bloc gras : ce qui n'est pas gras devient l'écart.
        const QVariantMap boldBlock { { "bold", true }, { "color", "#ffffff" } };
        const QList<Run> fromBold = fromJson(QJsonArray::fromVariantList(RichTextTools::readDocument(&document, boldBlock).value("runs").toList()));
        QVERIFY(fromBold.size() >= 2);
        QVERIFY(!fromBold.at(0).bold.isValid());               // « Première » : gras comme le bloc
        QCOMPARE(fromBold.at(1).bold, QVariant(false));         // le reste : pas gras
    }

    void boldOnASelectionOfTheEditorStaysOnTheSelection()
    {
        const QString text = QStringLiteral("Jésus est la lumière du monde");
        const QVariantMap block { { "bold", false }, { "color", "" } };
        QTextDocument document;
        RichTextTools::loadDocument(&document, text, {}, block);
        QCOMPARE(RichTextTools::stateOf(&document, 10, 20, block).value("bold").toString(), QString("off"));
        RichTextTools::applyDocument(&document, 10, 20, "bold", true);
        QCOMPARE(RichTextTools::stateOf(&document, 10, 20, block).value("bold").toString(), QString("on"));
        QCOMPARE(RichTextTools::stateOf(&document, 0, 20, block).value("bold").toString(), QString("mixed"));
        const QList<Run> runs = fromJson(QJsonArray::fromVariantList(RichTextTools::readDocument(&document, block).value("runs").toList()));
        QCOMPARE(runs.size(), 3);
        QCOMPARE(runs.at(1).text, QString("la lumière"));
        QCOMPARE(runs.at(1).bold, QVariant(true));
        QVERIFY(!runs.at(0).bold.isValid() && !runs.at(2).bold.isValid());
    }
};

QTEST_MAIN(RichTextTest)
#include "tst_richtext.moc"
