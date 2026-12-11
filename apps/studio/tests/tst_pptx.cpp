// Import PowerPoint : analyse de la présentation d'essai (samples/presentations/lyne-exemple.pptx,
// contenu original fabriqué par tools/make-pptx-sample.py) et fichiers qui ne sont pas des présentations.

#include "content/PptxReader.h"

#include <QFile>
#include <QJsonArray>
#include <QTemporaryDir>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QtTest>

using namespace lyne;

class PptxTest : public QObject
{
    Q_OBJECT

private:
    static QString sample() { return QStringLiteral(LYNE_REPO_DIR "/samples/presentations/lyne-exemple.pptx"); }
    static QJsonArray objectsOf(const PptxAnalysis &a, int slide) { return a.slides.at(slide).content.value("objects").toArray(); }
    static QJsonObject textContaining(const PptxAnalysis &a, int slide, const QString &text)
    {
        for (const QJsonValue &v : objectsOf(a, slide)) {
            if (v.toObject().value("type").toString() == "text" && v.toObject().value("text").toString().contains(text))
                return v.toObject();
        }
        return {};
    }
    static QStringList outcomes(const PptxAnalysis &a, int slide, const QString &element)
    {
        QStringList list;
        for (const PptxReportLine &line : a.report) {
            if (line.slide == slide && line.element == element)
                list << line.outcome;
        }
        return list;
    }

    // Une copie de la présentation d'essai dont une partie est remplacée.
    static QString variant(QTemporaryDir &dir, const QString &name, const QString &part, const QByteArray &replacement)
    {
        QZipReader reader(sample());
        const QString out = dir.filePath(name);
        QZipWriter writer(out);
        for (const auto &info : reader.fileInfoList())
            writer.addFile(info.filePath, info.filePath == part ? replacement : reader.fileData(info.filePath));
        writer.close();
        return out;
    }

private slots:
    void initTestCase()
    {
        if (!QFile::exists(sample()))
            QSKIP("Présentation d'essai absente : lancer python3 -I tools/make-pptx-sample.py");
    }

    void slidesTitlesNotesAndSizeAreRead()
    {
        const PptxAnalysis a = PptxReader::analyze(sample(), { "Helvetica Neue", "Arial" });
        QVERIFY2(a.ok, qPrintable(a.error));
        QCOMPARE(a.title, QString("Présentation d'exemple Lyne"));
        QCOMPARE(a.aspectLabel, QString("16:9"));
        QCOMPARE(a.slides.size(), 4);
        QCOMPARE(a.slides.at(0).title, QString("Bienvenue au culte d'essai"));
        QCOMPARE(a.slides.at(1).title, QString("Annonces de la semaine"));
        QCOMPARE(a.slides.at(2).title, QString("Diapositive 3"));            // pas de titre : numéroté
        QCOMPARE(a.slides.at(3).title, QString("Vidéo d'exemple"));
        QCOMPARE(a.slides.at(0).notes, QString("Accueillir l'assemblée, puis annoncer le premier chant."));
        QVERIFY(a.slides.at(1).notes.isEmpty());
        QCOMPARE(a.slides.at(3).notes, QString("Lancer la vidéo, puis reprendre la parole à la fin."));
        QCOMPARE(a.sha256.size(), 64);
        QCOMPARE(a.media.size(), 2);                                         // l'image (partagée) et la vidéo
    }

    void textKeepsItsPlaceSizeColourAndAlignment()
    {
        const PptxAnalysis a = PptxReader::analyze(sample(), { "Helvetica Neue", "Arial" });
        // Fond uni de la diapositive 1.
        QCOMPARE(a.slides.at(0).content.value("background").toObject().value("color").toString(), QString("#14213d"));
        // Titre : position héritée de la disposition (1 524 000 EMU = 1/8 de la largeur, moins la marge intérieure).
        const QJsonObject title = textContaining(a, 0, "Bienvenue");
        QCOMPARE(title.value("role").toString(), QString("title"));
        QCOMPARE(title.value("color").toString(), QString("#ffffff"));
        QCOMPARE(title.value("align").toString(), QString("center"));
        QCOMPARE(title.value("size").toInt(), 88);                           // 44 pt du masque × 2 px par point
        QCOMPARE(title.value("weight").toInt(), 700);
        QVERIFY(qAbs(title.value("x").toDouble() - (1524000.0 + 91440) / 12192000) < 0.001);
        // Sous-titre : couleur du thème (accent1), taille du passage.
        const QJsonObject subtitle = textContaining(a, 0, "Présentation d'exemple");
        QCOMPARE(subtitle.value("color").toString(), QString("#f2a31b"));
        QCOMPARE(subtitle.value("size").toInt(), 48);
        QCOMPARE(subtitle.value("font").toString(), QString("Helvetica Neue"));
        // Puces : écrites « • », mise en forme mixte signalée.
        const QJsonObject body = textContaining(a, 1, "Repas partagé");
        QCOMPARE(body.value("text").toString(), QString("• Repas partagé dimanche à midi\n• Répétition de la chorale jeudi soir\n• Inscriptions ouvertes"));
        QCOMPARE(body.value("size").toInt(), 56);                            // 28 pt du style de corps
        QVERIFY(outcomes(a, 2, "Texte").contains("fallback"));
        QVERIFY(outcomes(a, 1, "Titre").contains("kept"));
    }

    void imagesShapesGroupsAndVideo()
    {
        const PptxAnalysis a = PptxReader::analyze(sample(), { "Helvetica Neue", "Arial" });
        // Diapositive 2 : l'image, à sa place, et la transition en fondu.
        bool image = false;
        for (const QJsonValue &v : objectsOf(a, 1)) {
            const QJsonObject o = v.toObject();
            if (o.value("type").toString() == "image") {
                image = o.value("mediaId").toString().startsWith(PptxReader::kMediaPrefix)
                     && qAbs(o.value("x").toDouble() - 7543800.0 / 12192000) < 0.001;
            }
        }
        QVERIFY(image);
        QCOMPARE(a.slides.at(1).content.value("transition").toObject().value("type").toString(), QString("fade"));
        // Diapositive 3 : bandeau transparent, rectangle arrondi, ellipse et tableau ignorés, rotation signalée,
        // groupe défait à la bonne place, fond dégradé.
        int shapes = 0;
        double bandOpacity = 0;
        double radius = 0;
        for (const QJsonValue &v : objectsOf(a, 2)) {
            const QJsonObject o = v.toObject();
            if (o.value("type").toString() != "shape")
                continue;
            ++shapes;
            if (o.value("color").toString() == "#2e86ab")
                bandOpacity = o.value("opacity").toDouble();
            if (o.value("color").toString() == "#f18f01")
                radius = o.value("radius").toDouble();
        }
        QCOMPARE(shapes, 4);                                                 // bandeau, arrondi, penché, fond du groupe
        QCOMPARE(bandOpacity, 0.8);
        QVERIFY(radius > 10);
        QVERIFY(outcomes(a, 3, "Forme « ellipse »").contains("ignored"));
        QVERIFY(outcomes(a, 3, "Tableau").contains("ignored"));
        QVERIFY(outcomes(a, 3, "Penché").contains("fallback"));
        QVERIFY(outcomes(a, 3, "Groupe").contains("converted"));
        const QJsonObject grouped = textContaining(a, 2, "Texte dans un groupe");
        // Enfant à (457 200 ; 457 200) dans un groupe ramené à moitié et posé à (609 600 ; 4 419 600).
        QVERIFY(qAbs(grouped.value("x").toDouble() - (609600.0 + 457200 * 0.5 + 91440) / 12192000) < 0.001);
        QCOMPARE(grouped.value("size").toInt(), 40);                         // taille du texte : non réduite par le groupe
        const QJsonObject bg = a.slides.at(2).content.value("background").toObject();
        QCOMPARE(bg.value("type").toString(), QString("gradient"));
        QCOMPARE(bg.value("from").toString(), QString("#0b132b"));
        QCOMPARE(bg.value("direction").toString(), QString("vertical"));
        // Diapositive 4 : la vidéo intégrée, l'animation ignorée.
        bool video = false;
        for (const QJsonValue &v : objectsOf(a, 3))
            video = video || v.toObject().value("type").toString() == "video";
        QVERIFY(video);
        QVERIFY(outcomes(a, 4, "Animations").contains("ignored"));
        QVERIFY(outcomes(a, 4, "Notes").contains("kept"));
        // Le rapport compte tout.
        QStringList lines;
        for (const PptxReportLine &line : a.report)
            lines << QString("%1|%2|%3").arg(line.slide).arg(line.element, line.outcome);
        QVERIFY2(a.count("kept") > 5 && a.count("ignored") >= 3 && a.count("fallback") >= 2 && a.count("converted") >= 1,
                 qPrintable(lines.join("  ;  ")));
    }

    void missingFontsAndOtherProportionsAreReported()
    {
        // Police absente du poste : signalée une fois.
        const PptxAnalysis noFonts = PptxReader::analyze(sample(), { "Arial" });
        QVERIFY(outcomes(noFonts, 1, "Police").contains("fallback"));
        // 4:3 : centré sur l'écran 16:9.
        QTemporaryDir dir;
        QByteArray presentation = PptxReader::part(sample(), "ppt/presentation.xml");
        presentation.replace("cx=\"12192000\" cy=\"6858000\"", "cx=\"9144000\" cy=\"6858000\"");
        const PptxAnalysis fourThree = PptxReader::analyze(variant(dir, "4-3.pptx", "ppt/presentation.xml", presentation), { "Helvetica Neue" });
        QVERIFY2(fourThree.ok, qPrintable(fourThree.error));
        QCOMPARE(fourThree.aspectLabel, QString("4:3"));
        QVERIFY(outcomes(fourThree, 0, "Proportions").contains("converted"));
        const QJsonObject title = textContaining(fourThree, 0, "Bienvenue");
        QVERIFY(title.value("x").toDouble() > 0.125);                        // décalé par la bande de gauche
    }

    void filesThatAreNotPresentationsAreRefusedClearly()
    {
        QTemporaryDir dir;
        QFile text(dir.filePath("faux.pptx"));
        QVERIFY(text.open(QIODevice::WriteOnly));
        text.write("ceci n'est pas une présentation");
        text.close();
        PptxAnalysis a = PptxReader::analyze(text.fileName());
        QVERIFY(!a.ok);
        QVERIFY(a.error.contains(".pptx"));
        a = PptxReader::analyze(dir.filePath("absent.pptx"));
        QVERIFY(!a.ok && a.error.startsWith("Fichier illisible"));
        // Un paquet Office qui n'est pas une présentation (document texte).
        const QString word = dir.filePath("texte.pptx");
        {
            QZipWriter writer(word);
            writer.addFile("[Content_Types].xml", "<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\"/>");
            writer.addFile("_rels/.rels", "<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                                          "<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"word/document.xml\"/></Relationships>");
            writer.addFile("word/document.xml", "<w:document xmlns:w=\"http://schemas.openxmlformats.org/wordprocessingml/2006/main\"/>");
        }
        a = PptxReader::analyze(word);
        QVERIFY(!a.ok);
        QVERIFY(a.error.startsWith("Présentation introuvable"));
        // XML endommagé dans une diapositive : la diapositive est signalée, les autres sont lues.
        const QString broken = variant(dir, "abime.pptx", "ppt/slides/slide3.xml", "<p:sld><non-fermé>");
        a = PptxReader::analyze(broken, { "Helvetica Neue" });
        QVERIFY(a.ok);
        QCOMPARE(a.slides.size(), 3);
        QVERIFY(outcomes(a, 3, "Diapositive").contains("ignored"));
    }
};

QTEST_MAIN(PptxTest)
#include "tst_pptx.moc"
