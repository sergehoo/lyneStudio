#include "content/TitleTemplates.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonObject>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::TitleTemplates", text);
}

const QString kAccent = QStringLiteral("#f2a31b");   // l'ambre de Lyne
const QString kInk = QStringLiteral("#0e1116");

QJsonObject motion(const QString &in, int durationMs, int delayMs = 0, const QString &out = QStringLiteral("fade"))
{
    return { { QStringLiteral("in"), in }, { QStringLiteral("out"), out }, { QStringLiteral("durationMs"), durationMs },
             { QStringLiteral("delayMs"), delayMs }, { QStringLiteral("holdMs"), 0 } };
}

QJsonObject placed(QJsonObject object, double x, double y, double w, double h)
{
    object.insert(QStringLiteral("id"), newId());
    object.insert(QStringLiteral("x"), x);
    object.insert(QStringLiteral("y"), y);
    object.insert(QStringLiteral("w"), w);
    object.insert(QStringLiteral("h"), h);
    return object;
}

QJsonObject text(const QString &role, const QString &value, int size, int weight, const QString &align, const QJsonObject &move)
{
    return { { QStringLiteral("type"), QStringLiteral("text") }, { QStringLiteral("role"), role }, { QStringLiteral("text"), value },
             { QStringLiteral("size"), size }, { QStringLiteral("weight"), weight }, { QStringLiteral("align"), align },
             { QStringLiteral("valign"), QStringLiteral("center") }, { QStringLiteral("motion"), move } };
}

QJsonObject shape(const QString &color, double opacity, const QJsonObject &move, double radius = 0.0)
{
    return { { QStringLiteral("type"), QStringLiteral("shape") }, { QStringLiteral("role"), QStringLiteral("shape") },
             { QStringLiteral("color"), color }, { QStringLiteral("opacity"), opacity }, { QStringLiteral("radius"), radius },
             { QStringLiteral("motion"), move } };
}

} // namespace

const QList<TitleTemplate> &titleTemplates()
{
    static const QList<TitleTemplate> templates {
        { QStringLiteral("lyrics-lines"), tr("Paroles — ligne à ligne"), QStringLiteral("lyrics"),
          tr("Les lignes d'une strophe apparaissent l'une après l'autre."),
          { { QStringLiteral("text"), tr("Paroles"),
              tr("Le jour se lève sur la ville\nLes rues s'éveillent doucement\nUn chant s'élève, simple et tranquille\nPorté par le vent"), true } } },
        { QStringLiteral("subtitle"), tr("Sous-titre"), QStringLiteral("subtitle"),
          tr("Une ligne en bas de l'image, sur un fond sombre qui la garde lisible."),
          { { QStringLiteral("text"), tr("Texte du sous-titre"), tr("Bienvenue à toutes et à tous"), false } } },
        { QStringLiteral("lower-third"), tr("Bandeau — nom et fonction"), QStringLiteral("lower-third"),
          tr("Un bandeau au tiers inférieur : un nom, et sa fonction en dessous."),
          { { QStringLiteral("name"), tr("Nom"), tr("Camille Durand"), false },
            { QStringLiteral("role"), tr("Fonction"), tr("Accueil et présentation"), false } } },
        { QStringLiteral("announcement"), tr("Annonce — titre et détail"), QStringLiteral("announcement"),
          tr("Un titre qui monte, un trait, puis le détail."),
          { { QStringLiteral("title"), tr("Titre"), tr("Repas partagé"), false },
            { QStringLiteral("body"), tr("Détail"), tr("Dimanche prochain à midi\ndans la grande salle"), true } } },
        { QStringLiteral("verse-words"), tr("Verset — mot à mot"), QStringLiteral("scripture"),
          tr("Le texte se révèle mot à mot, puis sa référence apparaît. Le texte est celui que vous saisissez."),
          { { QStringLiteral("text"), tr("Texte"), tr("Texte d'exemple, inventé pour l'aperçu de ce modèle."), true },
            { QStringLiteral("reference"), tr("Référence"), tr("Livre 1:1"), false } } },
        { QStringLiteral("countdown"), tr("Compte à rebours — avant le début"), QStringLiteral("countdown"),
          tr("Un grand décompte, qui démarre quand la diapositive passe à l'antenne."),
          { { QStringLiteral("minutes"), tr("Minutes"), QStringLiteral("5"), false },
            { QStringLiteral("caption"), tr("Texte sous le décompte"), tr("Le culte commence bientôt"), false } } },
        { QStringLiteral("bumper"), tr("Bumper — titre plein écran"), QStringLiteral("bumper"),
          tr("Un titre en capitales qui s'avance, entre deux filets, et une ligne en dessous."),
          { { QStringLiteral("title"), tr("Titre"), tr("Un nouveau départ"), false },
            { QStringLiteral("tagline"), tr("Ligne du dessous"), tr("Série de janvier"), false } } },
        { QStringLiteral("sermon-opening"), tr("Ouverture de prédication"), QStringLiteral("sermon"),
          tr("La série, le titre qui se dévoile, puis le nom de la personne qui prêche."),
          { { QStringLiteral("series"), tr("Série"), tr("Les chemins du matin"), false },
            { QStringLiteral("title"), tr("Titre"), tr("Marcher dans la lumière"), false },
            { QStringLiteral("speaker"), tr("Par"), tr("Camille Durand"), false } } },
    };
    return templates;
}

const TitleTemplate *titleTemplate(const QString &id)
{
    for (const TitleTemplate &entry : titleTemplates()) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

QString titleCategoryLabel(const QString &category)
{
    if (category == QLatin1String("lyrics"))
        return tr("Paroles");
    if (category == QLatin1String("subtitle"))
        return tr("Sous-titres");
    if (category == QLatin1String("lower-third"))
        return tr("Bandeaux");
    if (category == QLatin1String("announcement"))
        return tr("Annonces");
    if (category == QLatin1String("scripture"))
        return tr("Versets");
    if (category == QLatin1String("countdown"))
        return tr("Compte à rebours");
    if (category == QLatin1String("bumper"))
        return tr("Bumpers");
    if (category == QLatin1String("sermon"))
        return tr("Prédication");
    return tr("Titres");
}

ServiceItem buildTitleItem(const QString &templateId, const QVariantMap &values, bool samples)
{
    ServiceItem item;
    const TitleTemplate *model = titleTemplate(templateId);
    if (!model)
        return item;

    // La valeur d'un champ : ce que l'opérateur a saisi, sinon l'exemple (aperçu) ou rien.
    const auto value = [&](const char *key) {
        const QString typed = values.value(QLatin1String(key)).toString().trimmed();
        if (!typed.isEmpty() || !samples)
            return typed;
        for (const TitleField &field : model->fields) {
            if (field.key == QLatin1String(key))
                return field.sample;
        }
        return QString();
    };
    const auto add = [](QJsonArray *objects, const QString &content, const QJsonObject &object) {
        if (!content.isEmpty())
            objects->append(object);
    };

    QJsonArray objects;
    QString title;
    QJsonObject transition { { QStringLiteral("type"), QStringLiteral("fade") }, { QStringLiteral("durationMs"), 400 } };
    const QString id = model->id;

    if (id == QLatin1String("lyrics-lines")) {
        title = value("text").section(QLatin1Char('\n'), 0, 0);
        add(&objects, value("text"), placed(text(QStringLiteral("body"), value("text"), 76, 600, QStringLiteral("center"),
                                                 motion(QStringLiteral("lines"), 1600)), 0.08, 0.14, 0.84, 0.72));
    } else if (id == QLatin1String("subtitle")) {
        title = value("text");
        QJsonObject line = text(QStringLiteral("body"), value("text"), 54, 600, QStringLiteral("center"), motion(QStringLiteral("fade"), 350));
        line.insert(QStringLiteral("scrim"), QJsonObject { { QStringLiteral("opacity"), 0.62 }, { QStringLiteral("padding"), 26 } });
        add(&objects, value("text"), placed(line, 0.08, 0.80, 0.84, 0.12));
        transition.insert(QStringLiteral("type"), QStringLiteral("cut"));   // un sous-titre en chasse un autre sans fondu
    } else if (id == QLatin1String("lower-third")) {
        title = value("name");
        if (!value("name").isEmpty() || !value("role").isEmpty()) {
            objects.append(placed(shape(kInk, 0.84, motion(QStringLiteral("mask"), 520), 6), 0.066, 0.765, 0.50, 0.13));
            objects.append(placed(shape(kAccent, 1.0, motion(QStringLiteral("rise"), 420)), 0.058, 0.765, 0.008, 0.13));
        }
        QJsonObject name = text(QStringLiteral("title"), value("name"), 58, 700, QStringLiteral("left"), motion(QStringLiteral("rise"), 520, 160));
        add(&objects, value("name"), placed(name, 0.084, 0.772, 0.47, 0.066));
        QJsonObject role = text(QStringLiteral("body"), value("role"), 34, 400, QStringLiteral("left"), motion(QStringLiteral("fade"), 520, 380));
        role.insert(QStringLiteral("color"), QStringLiteral("#d0d6e0"));
        add(&objects, value("role"), placed(role, 0.084, 0.838, 0.47, 0.046));
    } else if (id == QLatin1String("announcement")) {
        title = value("title");
        add(&objects, value("title"), placed(text(QStringLiteral("title"), value("title"), 112, 700, QStringLiteral("center"),
                                                  motion(QStringLiteral("rise"), 700)), 0.08, 0.20, 0.84, 0.24));
        if (!value("title").isEmpty() && !value("body").isEmpty())
            objects.append(placed(shape(kAccent, 1.0, motion(QStringLiteral("mask"), 500, 300)), 0.44, 0.475, 0.12, 0.006));
        add(&objects, value("body"), placed(text(QStringLiteral("body"), value("body"), 56, 500, QStringLiteral("center"),
                                                 motion(QStringLiteral("fade"), 600, 520)), 0.12, 0.52, 0.76, 0.30));
    } else if (id == QLatin1String("verse-words")) {
        title = value("reference").isEmpty() ? value("text").left(40) : value("reference");
        add(&objects, value("text"), placed(text(QStringLiteral("body"), value("text"), 68, 500, QStringLiteral("center"),
                                                 motion(QStringLiteral("words"), 2400)), 0.10, 0.16, 0.80, 0.58));
        QJsonObject reference = text(QStringLiteral("caption"), value("reference"), 40, 600, QStringLiteral("center"),
                                     motion(QStringLiteral("fade"), 500, 2400));
        reference.insert(QStringLiteral("color"), kAccent);
        add(&objects, value("reference"), placed(reference, 0.10, 0.79, 0.80, 0.08));
    } else if (id == QLatin1String("countdown")) {
        const int minutes = qBound(1, value("minutes").toInt() > 0 ? value("minutes").toInt() : 5, 180);
        title = tr("Compte à rebours %1:00").arg(minutes);
        QJsonObject clock { { QStringLiteral("type"), QStringLiteral("countdown") }, { QStringLiteral("role"), QStringLiteral("title") },
                            { QStringLiteral("seconds"), minutes * 60 }, { QStringLiteral("size"), 300 }, { QStringLiteral("weight"), 700 },
                            { QStringLiteral("align"), QStringLiteral("center") }, { QStringLiteral("valign"), QStringLiteral("center") },
                            { QStringLiteral("motion"), motion(QStringLiteral("zoom"), 700) } };
        objects.append(placed(clock, 0.15, 0.20, 0.70, 0.42));
        add(&objects, value("caption"), placed(text(QStringLiteral("body"), value("caption"), 56, 500, QStringLiteral("center"),
                                                    motion(QStringLiteral("fade"), 600, 420)), 0.10, 0.68, 0.80, 0.12));
    } else if (id == QLatin1String("bumper")) {
        title = value("title");
        if (!value("title").isEmpty()) {
            objects.append(placed(shape(kAccent, 1.0, motion(QStringLiteral("mask"), 700)), 0.30, 0.325, 0.40, 0.005));
            objects.append(placed(shape(kAccent, 1.0, motion(QStringLiteral("mask"), 700, 150)), 0.30, 0.672, 0.40, 0.005));
        }
        QJsonObject big = text(QStringLiteral("title"), value("title"), 150, 800, QStringLiteral("center"), motion(QStringLiteral("zoom"), 900, 120));
        big.insert(QStringLiteral("uppercase"), true);
        big.insert(QStringLiteral("letterSpacing"), 12);
        add(&objects, value("title"), placed(big, 0.06, 0.35, 0.88, 0.24));
        QJsonObject tagline = text(QStringLiteral("body"), value("tagline"), 42, 500, QStringLiteral("center"), motion(QStringLiteral("fade"), 600, 800));
        tagline.insert(QStringLiteral("uppercase"), true);
        tagline.insert(QStringLiteral("letterSpacing"), 8);
        add(&objects, value("tagline"), placed(tagline, 0.10, 0.585, 0.80, 0.07));
    } else if (id == QLatin1String("sermon-opening")) {
        title = value("title");
        QJsonObject series = text(QStringLiteral("caption"), value("series"), 40, 600, QStringLiteral("left"), motion(QStringLiteral("fade"), 500));
        series.insert(QStringLiteral("uppercase"), true);
        series.insert(QStringLiteral("letterSpacing"), 10);
        series.insert(QStringLiteral("color"), kAccent);
        add(&objects, value("series"), placed(series, 0.10, 0.25, 0.80, 0.07));
        add(&objects, value("title"), placed(text(QStringLiteral("title"), value("title"), 124, 700, QStringLiteral("left"),
                                                  motion(QStringLiteral("mask"), 900, 250)), 0.10, 0.33, 0.80, 0.30));
        if (!value("title").isEmpty() && !value("speaker").isEmpty())
            objects.append(placed(shape(kAccent, 1.0, motion(QStringLiteral("mask"), 500, 800)), 0.10, 0.655, 0.07, 0.006));
        add(&objects, value("speaker"), placed(text(QStringLiteral("body"), value("speaker"), 46, 500, QStringLiteral("left"),
                                                    motion(QStringLiteral("rise"), 600, 950)), 0.10, 0.68, 0.80, 0.07));
    }

    if (objects.isEmpty())
        return item;   // rien à montrer : pas de diapositive vide au déroulé

    item.id = newId();
    item.kind = QStringLiteral("title");
    item.title = title.isEmpty() ? model->name : title.simplified();
    item.payload = { { QStringLiteral("templateId"), model->id }, { QStringLiteral("category"), model->category } };
    Slide slide;
    slide.id = newId();
    slide.label = model->name;
    slide.content = {
        { QStringLiteral("layout"), model->category == QLatin1String("countdown") ? QStringLiteral("countdown") : QStringLiteral("title") },
        { QStringLiteral("background"), QJsonObject { { QStringLiteral("type"), QStringLiteral("theme") } } },
        { QStringLiteral("objects"), objects },
        { QStringLiteral("transition"), transition },
    };
    item.slides.append(slide);
    return item;
}

} // namespace lyne
