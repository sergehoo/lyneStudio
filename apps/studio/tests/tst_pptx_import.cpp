// Import PowerPoint, de bout en bout : import modifiable de la présentation d'essai (médias extraits,
// vidéo testée au décodage, original gardé et intact, une seule étape à annuler), vidéo illisible
// écartée, import aplati (rendu des pages PDF réel ; LibreOffice remplacé par un faux programme qui
// fournit un PDF préparé, puisqu'il n'est pas installé sur ce poste).

#include "app/PresentationImporter.h"
#include "app/StudioController.h"
#include "content/PdfPages.h"
#include "data/Library.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"

#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QPainter>
#include <QPdfWriter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtCore/private/qzipreader_p.h>
#include <QtCore/private/qzipwriter_p.h>
#include <QtTest>

using namespace lyne;

class PptxImportTest : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<ServiceDocument> m_document;
    std::unique_ptr<LiveSession> m_live;
    std::unique_ptr<StudioController> m_studio;
    std::unique_ptr<PresentationImporter> m_importer;

    static QString sample() { return QStringLiteral(LYNE_REPO_DIR "/samples/presentations/lyne-exemple.pptx"); }
    static QByteArray hashOf(const QString &path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return {};
        QCryptographicHash hash(QCryptographicHash::Sha256);
        hash.addData(&file);
        return hash.result().toHex();
    }
    bool analyze(const QString &path)
    {
        QSignalSpy done(m_importer.get(), &PresentationImporter::analyzed);
        m_importer->analyze(QUrl::fromLocalFile(path));
        return done.wait(10000) && done.first().at(0).toBool();
    }
    int importAndWait(bool flat, QString *message = nullptr)
    {
        QSignalSpy done(m_importer.get(), &PresentationImporter::finished);
        flat ? m_importer->importFlat("owned") : m_importer->importEditable("owned");
        if (!done.wait(30000))
            return -2;
        if (message)
            *message = done.first().at(1).toString();
        return done.first().at(2).toInt();
    }

private slots:
    void initTestCase()
    {
        if (!QFile::exists(sample()))
            QSKIP("Présentation d'essai absente : lancer python3 -I tools/make-pptx-sample.py");
    }

    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = std::make_unique<Library>();
        QVERIFY(m_library->open(m_dir->filePath("bibliotheque")));
        m_document = std::make_unique<ServiceDocument>(m_library.get());
        m_live = std::make_unique<LiveSession>(m_document.get(), m_library.get());
        m_studio = std::make_unique<StudioController>(m_library.get(), m_document.get(), m_live.get());
        m_importer = std::make_unique<PresentationImporter>(m_library.get(), m_studio.get());
        QVERIFY(m_studio->newService("Culte"));
    }

    void cleanup()
    {
        qunsetenv("LYNE_SOFFICE");
        m_importer.reset();
        m_studio.reset();
        m_live.reset();
        m_document.reset();
        m_library.reset();
        m_dir.reset();
    }

    void editableImportKeepsTextMediaNotesAndTheOriginal()
    {
        const QByteArray before = hashOf(sample());
        QVERIFY(analyze(sample()));
        QString message;
        const int index = importAndWait(false, &message);
        QVERIFY2(index >= 0, qPrintable(message));
        const ServiceItem &item = m_document->service().items.at(index);
        QCOMPARE(item.kind, QString("presentation"));
        QCOMPARE(item.title, QString("Présentation d'exemple Lyne"));
        QCOMPARE(item.slides.size(), 4);
        QCOMPARE(item.slides.at(0).label, QString("Bienvenue au culte d'essai"));
        QCOMPARE(item.slides.at(3).notes, QString("Lancer la vidéo, puis reprendre la parole à la fin."));
        QCOMPARE(item.payload.value("mode").toString(), QString("editable"));
        QVERIFY(item.payload.value("report").toArray().size() > 10);

        // Médias : enregistrés dans la bibliothèque, copiés chez Lyne, avec leur provenance ; la vidéo a été décodée.
        const QList<MediaAsset> assets = m_library->media();
        QCOMPARE(assets.size(), 2);
        for (const MediaAsset &asset : assets) {
            QVERIFY(asset.managed && asset.exists());
            QCOMPARE(asset.provenance.source, QString("Présentation « lyne-exemple.pptx »"));
            QCOMPARE(asset.provenance.rightsStatus, QString("owned"));
            if (asset.kind == "video") {
                QVERIFY2(asset.durationMs > 2000, qPrintable(QString::number(asset.durationMs)));
                QCOMPARE(asset.width, 1280);
                QVERIFY(!asset.videoCodec.isEmpty());
            } else {
                QCOMPARE(asset.kind, QString("image"));
                QVERIFY(asset.width > 0);
            }
        }
        // Les diapositives renvoient aux vrais médias : plus aucune référence provisoire.
        const QString content = QString::fromUtf8(QJsonDocument(item.slides.at(3).content).toJson());
        QVERIFY(!content.contains(PptxReader::kMediaPrefix));
        QVERIFY(content.contains("\"video\""));
        // La diapositive se résout et se dessine avec ses objets.
        const QVariantMap resolved = m_live->resolvedSlide(index, 1);
        QVERIFY(resolved.value("objects").toList().size() >= 3);
        QVERIFY(resolved.value("missingMedia").toStringList().isEmpty());

        // L'original : intact, et une copie gardée dans la bibliothèque du poste.
        QCOMPARE(hashOf(sample()), before);
        const QString kept = item.payload.value("original").toString();
        QVERIFY(QFile::exists(kept));
        QCOMPARE(hashOf(kept), before);

        // Une seule étape à annuler.
        QVERIFY(m_studio->undo());
        QCOMPARE(m_document->service().items.size(), 0);
    }

    void anUnreadableVideoIsLeftOutAndReported()
    {
        QZipReader reader(sample());
        const QString broken = m_dir->filePath("video-abimee.pptx");
        {
            QZipWriter writer(broken);
            for (const auto &info : reader.fileInfoList())
                writer.addFile(info.filePath, info.filePath == "ppt/media/media1.mp4" ? QByteArray(4096, 'x') : reader.fileData(info.filePath));
        }
        QVERIFY(analyze(broken));
        QString message;
        const int index = importAndWait(false, &message);
        QVERIFY2(index >= 0, qPrintable(message));
        const ServiceItem &item = m_document->service().items.at(index);
        // La vidéo n'est ni dans la bibliothèque ni sur la diapositive, et le rapport le dit.
        for (const MediaAsset &asset : m_library->media())
            QVERIFY(asset.kind != "video");
        for (const QJsonValue &object : item.slides.at(3).content.value("objects").toArray())
            QVERIFY(object.toObject().value("type").toString() != "video");
        bool reported = false;
        for (const PptxReportLine &line : m_importer->lastAnalysis().report)
            reported = reported || (line.element == "Vidéo" && line.outcome == "ignored" && line.detail.contains("illisible"));
        QVERIFY(reported);
        // Aucun fichier orphelin dans le dossier des médias.
        QCOMPARE(QDir(m_library->mediaDirectory()).entryList({ "*.mp4" }, QDir::Files).size(), 0);
    }

    void pdfPagesAreRenderedToImages()
    {
        if (!PdfPages::available())
            QSKIP("Rendu PDF indisponible sur ce système");
        const QString pdf = m_dir->filePath("pages.pdf");
        const QList<QColor> colors { QColor("#c0392b"), QColor("#27ae60"), QColor("#2980b9") };
        {
            QPdfWriter writer(pdf);
            writer.setPageSize(QPageSize(QSizeF(254, 142.875), QPageSize::Millimeter));   // 16:9
            writer.setPageMargins(QMarginsF(0, 0, 0, 0));
            QPainter painter(&writer);
            for (int i = 0; i < colors.size(); ++i) {
                if (i > 0)
                    writer.newPage();
                painter.fillRect(QRect(0, 0, writer.width(), writer.height()), colors.at(i));
            }
        }
        QString error;
        const QList<QImage> pages = PdfPages::render(pdf, 1920, &error);
        QVERIFY2(pages.size() == 3, qPrintable(error));
        for (int i = 0; i < pages.size(); ++i) {
            QCOMPARE(pages.at(i).width(), 1920);
            QVERIFY(qAbs(pages.at(i).height() - 1080) <= 2);
            const QColor centre = pages.at(i).pixelColor(960, 540);
            QVERIFY2(qAbs(centre.red() - colors.at(i).red()) + qAbs(centre.green() - colors.at(i).green()) + qAbs(centre.blue() - colors.at(i).blue()) < 30,
                     qPrintable(centre.name()));
        }
        QVERIFY(PdfPages::render(m_dir->filePath("absent.pdf"), 1920, &error).isEmpty());
        QVERIFY(!error.isEmpty());
    }

    void flatImportNeedsLibreOfficeAndKeepsTitlesAndNotes()
    {
        // Sans LibreOffice : indisponible, et la raison est dite.
        qputenv("LYNE_SOFFICE", m_dir->filePath("absent/soffice").toUtf8());
        QVERIFY(!m_importer->isFlatAvailable());
        QVERIFY(m_importer->flatUnavailableReason().contains("LibreOffice"));
        if (!PdfPages::available())
            QSKIP("Rendu PDF indisponible sur ce système");

        // Un faux LibreOffice : il fournit un PDF préparé de quatre pages, comme le vrai le ferait.
        const QString prepared = m_dir->filePath("prepare.pdf");
        {
            QPdfWriter writer(prepared);
            writer.setPageSize(QPageSize(QSizeF(254, 142.875), QPageSize::Millimeter));
            writer.setPageMargins(QMarginsF(0, 0, 0, 0));
            QPainter painter(&writer);
            for (int i = 0; i < 4; ++i) {
                if (i > 0)
                    writer.newPage();
                painter.fillRect(QRect(0, 0, writer.width(), writer.height()), QColor::fromHsv(i * 80, 200, 200));
            }
        }
        const QString fake = m_dir->filePath("soffice");
        {
            QFile script(fake);
            QVERIFY(script.open(QIODevice::WriteOnly));
            script.write("#!/bin/sh\nout=\"\"; file=\"\"\nwhile [ $# -gt 0 ]; do case \"$1\" in --outdir) out=\"$2\"; shift;; *) file=\"$1\";; esac; shift; done\n"
                         "base=$(basename \"$file\"); base=\"${base%.*}\"\ncp \"" + prepared.toUtf8() + "\" \"$out/$base.pdf\"\n");
            script.close();
            script.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        }
        qputenv("LYNE_SOFFICE", fake.toUtf8());
        QVERIFY(m_importer->isFlatAvailable());
        QVERIFY(analyze(sample()));
        QString message;
        const int index = importAndWait(true, &message);
        QVERIFY2(index >= 0, qPrintable(message));
        const ServiceItem &item = m_document->service().items.at(index);
        QCOMPARE(item.payload.value("mode").toString(), QString("flat"));
        QCOMPARE(item.slides.size(), 4);
        QCOMPARE(item.slides.at(1).label, QString("Annonces de la semaine"));
        QCOMPARE(item.slides.at(0).notes, QString("Accueillir l'assemblée, puis annoncer le premier chant."));
        QCOMPARE(item.slides.at(1).content.value("transition").toObject().value("type").toString(), QString("fade"));
        // Chaque diapositive est une image, montrée entière.
        const QJsonObject bg = item.slides.at(2).content.value("background").toObject();
        QCOMPARE(bg.value("type").toString(), QString("media"));
        QCOMPARE(bg.value("fit").toString(), QString("contain"));
        const MediaAsset page = m_library->mediaAsset(bg.value("mediaId").toString());
        QVERIFY(page.exists() && page.kind == "image" && page.width == 1920);
        QCOMPARE(QImage(page.path).pixelColor(960, 540).hue() / 40, QColor::fromHsv(160, 200, 200).hue() / 40);
        QVERIFY(QFile::exists(item.payload.value("original").toString()));
    }
};

QTEST_MAIN(PptxImportTest)
#include "tst_pptx_import.moc"
