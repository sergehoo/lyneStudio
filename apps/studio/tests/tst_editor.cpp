// Fonds et éditeur de diapositive : dégradé, cadrage, opacité, assombrissement, boucle ; objets placés,
// redimensionnés, ordonnés ; tout est annulable.

#include "app/StudioController.h"
#include "data/Library.h"
#include "media/MediaEngine.h"
#include "presentation/LiveSession.h"
#include "presentation/ServiceDocument.h"
#include "presentation/SlideResolver.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace lyne;

class EditorTest : public QObject
{
    Q_OBJECT

private:
    std::unique_ptr<QTemporaryDir> m_dir;
    std::unique_ptr<Library> m_library;
    std::unique_ptr<ServiceDocument> m_document;
    std::unique_ptr<LiveSession> m_live;
    std::unique_ptr<StudioController> m_studio;
    QString m_image;
    QString m_video;

    QVariantMap background() const { return m_live->resolvedSlide(0, 0).value("background").toMap(); }
    QJsonObject stored() const { return m_document->service().items.at(0).slides.at(0).content.value("background").toObject(); }
    QJsonObject object(int index) const
    {
        return m_document->service().items.at(0).slides.at(0).content.value("objects").toArray().at(index).toObject();
    }

private slots:
    void init()
    {
        m_dir = std::make_unique<QTemporaryDir>();
        m_library = std::make_unique<Library>();
        QVERIFY(m_library->open(m_dir->filePath("bibliotheque")));
        m_document = std::make_unique<ServiceDocument>(m_library.get());
        m_live = std::make_unique<LiveSession>(m_document.get(), m_library.get());
        m_studio = std::make_unique<StudioController>(m_library.get(), m_document.get(), m_live.get());
        for (const char *kind : { "image", "video" }) {
            MediaAsset asset;
            asset.name = QString("Fond %1").arg(kind);
            asset.kind = kind;
            asset.path = m_dir->filePath(QString("fond.%1").arg(kind));
            QFile file(asset.path);
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("x");
            file.close();
            QVERIFY(m_library->saveMedia(asset));
            (QLatin1String(kind) == QLatin1String("image") ? m_image : m_video) = asset.id;
        }
        QVERIFY(m_studio->newService("Culte"));
        QCOMPARE(m_studio->addAnnouncement("Repas partagé", "Dimanche prochain à midi"), 0);
    }

    void cleanup()
    {
        m_studio.reset();
        m_live.reset();
        m_document.reset();
        m_library.reset();
        m_dir.reset();
    }

    void aSlideGetsItsOwnColourOrGradient()
    {
        QCOMPARE(stored().value("type").toString(), QString("theme"));
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "gradient" }, { "from", "#102040" }, { "to", "#000000" } }));
        QCOMPARE(background().value("kind").toString(), QString("gradient"));
        QCOMPARE(background().value("from").toString(), QString("#102040"));
        QVERIFY(!background().value("horizontal").toBool());
        QVERIFY(m_studio->setBackgroundOption(0, 0, "direction", "horizontal"));
        QVERIFY(background().value("horizontal").toBool());
        QCOMPARE(background().value("from").toString(), QString("#102040"));       // le reste du fond est gardé
        QVERIFY(m_studio->setBackgroundOption(0, 0, "to", "#203050"));
        QCOMPARE(background().value("to").toString(), QString("#203050"));

        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "color" }, { "color", "#123456" } }));
        QCOMPARE(background().value("color").toString(), QString("#123456"));
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "gradient" } }));       // sans couleurs : un dégradé par défaut, pas du noir sur noir
        QVERIFY(background().value("from").toString() != background().value("to").toString());

        // Chaque retouche s'annule.
        QVERIFY(m_studio->undo());
        QCOMPARE(background().value("kind").toString(), QString("color"));
        QVERIFY(!m_studio->setSlideBackground(0, 0, { { "type", "arc-en-ciel" } }));
        QVERIFY(!m_studio->setSlideBackground(9, 0, { { "type", "color" } }));
    }

    void anImageOrVideoBackgroundIsFramedDimmedAndLooped()
    {
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "media" }, { "mediaId", m_image } }));
        QCOMPARE(background().value("kind").toString(), QString("image"));
        QCOMPARE(background().value("fit").toString(), QString("cover"));            // un fond remplit l'écran
        QCOMPARE(background().value("opacity").toDouble(), 1.0);
        QCOMPARE(background().value("dim").toDouble(), 0.0);

        QVERIFY(m_studio->setBackgroundOption(0, 0, "fit", "contain"));
        QVERIFY(m_studio->setBackgroundOption(0, 0, "dim", 0.4));
        QVERIFY(m_studio->setBackgroundOption(0, 0, "opacity", 0.7));
        QCOMPARE(background().value("fit").toString(), QString("contain"));
        QCOMPARE(background().value("dim").toDouble(), 0.4);
        QCOMPARE(background().value("opacity").toDouble(), 0.7);
        QCOMPARE(stored().value("mediaId").toString(), m_image);                     // le média n'a pas bougé
        // Valeurs aberrantes : bornées, jamais transmises telles quelles.
        QVERIFY(m_studio->setBackgroundOption(0, 0, "dim", 7));
        QVERIFY(m_studio->setBackgroundOption(0, 0, "opacity", -3));
        QCOMPARE(background().value("dim").toDouble(), 0.95);
        QCOMPARE(background().value("opacity").toDouble(), 0.05);
        QVERIFY(m_studio->setBackgroundOption(0, 0, "fit", "étiré"));                // cadrage inconnu : celui d'un fond
        QCOMPARE(background().value("fit").toString(), QString("cover"));

        // Une vidéo en fond tourne en boucle, sauf demande contraire.
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "media" }, { "mediaId", m_video } }));
        QCOMPARE(background().value("kind").toString(), QString("video"));
        QVERIFY(background().value("loop").toBool());
        QVERIFY(m_studio->setBackgroundOption(0, 0, "loop", false));
        QVERIFY(!background().value("loop").toBool());

        // Le média d'un élément « média », lui, est montré en entier et suit le réglage de l'élément.
        QCOMPARE(m_studio->addMedia(m_video), 1);
        const QVariantMap own = m_live->resolvedSlide(1, 0).value("background").toMap();
        QCOMPARE(own.value("fit").toString(), QString("contain"));
        QVERIFY(!own.contains("loop"));

        QVERIFY(!m_studio->setSlideBackground(0, 0, { { "type", "media" }, { "mediaId", "inconnu" } }));
        QVERIFY(!m_studio->setBackgroundOption(0, 0, "paillettes", true));
        // Le fond du thème ne se retouche pas ici : il se règle dans le thème.
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "theme" } }));
        QVERIFY(!m_studio->setBackgroundOption(0, 0, "dim", 0.5));
        QCOMPARE(background().value("dim").toDouble(), 0.0);
    }

    void aLiveVideoBackgroundKeepsPlayingWhileTheSlideIsEdited()
    {
        MediaEngine engine;
        engine.setMuted(true);
        m_live->setMediaEngine(&engine);
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "media" }, { "mediaId", m_video } }));
        QVERIFY(m_live->goTo(0, 0));
        // À l'antenne : le fond vidéo est chargé, en boucle.
        QCOMPARE(engine.source(), QUrl::fromLocalFile(m_library->mediaAsset(m_video).path));
        QVERIFY(engine.isLooping());

        // Retoucher la diapositive en direct (texte, objet, assombrissement) ne recharge pas le média.
        QSignalSpy reloaded(&engine, &MediaEngine::sourceChanged);
        const QString text = m_studio->addObject(0, 0, "text");
        QVERIFY(m_studio->updateObject(0, 0, text, { { "x", 0.2 }, { "y", 0.2 }, { "w", 0.4 }, { "h", 0.2 } }));
        QVERIFY(m_studio->setBackgroundOption(0, 0, "dim", 0.3));
        QVERIFY(m_studio->setBackgroundOption(0, 0, "fit", "contain"));
        QCOMPARE(reloaded.count(), 0);
        QCOMPARE(m_live->programSlide().value("background").toMap().value("dim").toDouble(), 0.3);   // l'antenne suit la retouche

        // La boucle, elle, s'applique tout de suite, sans recharger.
        QVERIFY(m_studio->setBackgroundOption(0, 0, "loop", false));
        QVERIFY(!engine.isLooping());
        QVERIFY(m_studio->undo());
        QVERIFY(engine.isLooping());
        QCOMPARE(reloaded.count(), 0);

        // Changer de média de fond, en revanche, charge le nouveau.
        QVERIFY(m_studio->setSlideBackground(0, 0, { { "type", "color" }, { "color", "#000000" } }));
        QVERIFY(engine.source().isEmpty());
        m_live->setMediaEngine(nullptr);
    }

    void objectsAreAddedPlacedResizedOrderedAndEverythingUndoes()
    {
        const int before = int(m_document->service().items.at(0).slides.at(0).content.value("objects").toArray().size());
        const QString text = m_studio->addObject(0, 0, "text");
        const QString shape = m_studio->addObject(0, 0, "shape");
        const QString image = m_studio->addObject(0, 0, "image", m_image);
        QVERIFY(!text.isEmpty() && !shape.isEmpty() && !image.isEmpty());
        QCOMPARE(m_document->service().items.at(0).slides.at(0).content.value("objects").toArray().size(), before + 3);
        QCOMPARE(object(before + 2).value("mediaId").toString(), m_image);

        // Déplacer et redimensionner (ce que fait la scène au relâchement de la souris).
        QVERIFY(m_studio->updateObject(0, 0, image, { { "x", 0.1 }, { "y", 0.2 }, { "w", 0.3 }, { "h", 0.25 } }));
        const QVariantMap placed = m_live->resolvedSlide(0, 0).value("objects").toList().at(before + 2).toMap();
        QCOMPARE(placed.value("x").toDouble(), 0.1);
        QCOMPARE(placed.value("h").toDouble(), 0.25);
        QVERIFY(!placed.value("autoPlaced").toBool());
        QVERIFY(!placed.value("source").toString().isEmpty());

        // Ordre des calques : la forme passe derrière le texte.
        QVERIFY(m_studio->reorderObject(0, 0, shape, -1));
        QCOMPARE(object(before).value("id").toString(), shape);
        QCOMPARE(object(before + 1).value("id").toString(), text);

        // Dupliquer la diapositive garde ses objets, sous de nouveaux identifiants de diapositive.
        QCOMPARE(m_studio->duplicateSlide(0, 0), 1);
        QCOMPARE(m_document->service().items.at(0).slides.at(1).content.value("objects").toArray().size(), before + 3);

        // Tout s'annule, dans l'ordre inverse.
        QVERIFY(m_studio->undo());                                                    // la duplication
        QCOMPARE(m_document->service().items.at(0).slides.size(), 1);
        QVERIFY(m_studio->undo());                                                    // l'ordre des calques
        QCOMPARE(object(before).value("id").toString(), text);
        QVERIFY(m_studio->undo());                                                    // le placement : l'image retrouve sa place d'origine
        QVERIFY(object(before + 2).value("x").toDouble() != 0.1);
        QCOMPARE(object(before + 2).value("id").toString(), image);
        QVERIFY(m_studio->redo());
        QCOMPARE(object(before + 2).value("x").toDouble(), 0.1);
        QVERIFY(m_studio->removeObject(0, 0, image));
        QCOMPARE(m_document->service().items.at(0).slides.at(0).content.value("objects").toArray().size(), before + 2);
    }
};

QTEST_MAIN(EditorTest)
#include "tst_editor.moc"
