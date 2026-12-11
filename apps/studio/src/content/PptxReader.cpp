#include "content/PptxReader.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageReader>
#include <QJsonArray>
#include <QPointF>
#include <QRectF>
#include <QSet>
#include <QUuid>
#include <QtCore/private/qzipreader_p.h>

#include <cmath>
#include <functional>
#include <optional>

namespace lyne {

namespace {

const QString kRelNs = QStringLiteral("http://schemas.openxmlformats.org/officeDocument/2006/relationships");
constexpr double kEmuPerInch = 914400.0;
constexpr double kEmuPerPoint = 12700.0;
constexpr double kStageWidth = 1920.0;
constexpr double kStageHeight = 1080.0;

QString tr(const char *text) { return QString::fromUtf8(text); }

// --- Petits outils XML (espaces de noms résolus : on compare le nom local) --------------------------
QDomElement child(const QDomElement &parent, const QString &name)
{
    for (QDomElement e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.localName() == name)
            return e;
    }
    return {};
}

QList<QDomElement> children(const QDomElement &parent, const QString &name = {})
{
    QList<QDomElement> list;
    for (QDomElement e = parent.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (name.isEmpty() || e.localName() == name)
            list << e;
    }
    return list;
}

QDomElement path(QDomElement e, const QStringList &names)
{
    for (const QString &name : names) {
        if (e.isNull())
            return {};
        e = child(e, name);
    }
    return e;
}

QDomElement descendant(const QDomElement &root, const QString &name)
{
    for (QDomElement e = root.firstChildElement(); !e.isNull(); e = e.nextSiblingElement()) {
        if (e.localName() == name)
            return e;
        const QDomElement found = descendant(e, name);
        if (!found.isNull())
            return found;
    }
    return {};
}

QString relAttr(const QDomElement &e, const QString &name)
{
    const QString value = e.attributeNS(kRelNs, name);
    return value.isEmpty() ? e.attribute(QStringLiteral("r:") + name) : value;
}

double num(const QDomElement &e, const char *attribute, double fallback = 0.0)
{
    bool ok = false;
    const double value = e.attribute(QLatin1String(attribute)).toDouble(&ok);
    return ok ? value : fallback;
}

// --- Le paquet : parties et relations -------------------------------------------------------------
struct Rel {
    QString type;      // dernier segment du type : slide, slideLayout, image, video…
    QString target;    // chemin résolu dans le paquet
    bool external = false;
};

class Package
{
public:
    explicit Package(const QString &file) : m_zip(file) {}
    bool readable() const { return m_zip.isReadable() && m_zip.status() == QZipReader::NoError; }
    bool has(const QString &name) const
    {
        const auto files = m_zip.fileInfoList();
        for (const auto &info : files) {
            if (info.filePath == name)
                return true;
        }
        return false;
    }
    QByteArray data(const QString &name) const { return const_cast<QZipReader &>(m_zip).fileData(name); }

    QDomElement xml(const QString &name, QString *error = nullptr) const
    {
        if (m_docs.contains(name))
            return m_docs.value(name).documentElement();
        const QByteArray bytes = data(name);
        QDomDocument doc;
        if (bytes.isEmpty()) {
            if (error)
                *error = tr("partie absente : %1").arg(name);
            return {};
        }
        const auto result = doc.setContent(bytes, QDomDocument::ParseOption::UseNamespaceProcessing);
        if (!result) {
            if (error)
                *error = tr("XML illisible dans %1 : %2 (ligne %3)").arg(name, result.errorMessage).arg(result.errorLine);
            return {};
        }
        m_docs.insert(name, doc);
        return doc.documentElement();
    }

    QHash<QString, Rel> rels(const QString &part) const
    {
        QHash<QString, Rel> map;
        const QFileInfo info(part);
        const QString folder = info.path() == QLatin1String(".") ? QString() : info.path();
        const QString relsName = (folder.isEmpty() ? QString() : folder + QLatin1Char('/')) + QStringLiteral("_rels/") + info.fileName()
            + QStringLiteral(".rels");
        const QDomElement root = xml(relsName);
        for (const QDomElement &e : children(root, QStringLiteral("Relationship"))) {
            Rel rel;
            rel.type = e.attribute(QStringLiteral("Type")).section(QLatin1Char('/'), -1);
            rel.external = e.attribute(QStringLiteral("TargetMode")) == QLatin1String("External");
            QString target = e.attribute(QStringLiteral("Target"));
            if (!rel.external) {
                target = target.startsWith(QLatin1Char('/')) ? target.mid(1)
                                                             : QDir::cleanPath((folder.isEmpty() ? QString() : folder + QLatin1Char('/')) + target);
            }
            rel.target = target;
            map.insert(e.attribute(QStringLiteral("Id")), rel);
        }
        return map;
    }

    QString relOfType(const QString &part, const QString &type) const
    {
        const auto map = rels(part);
        for (const Rel &rel : map) {
            if (rel.type == type && !rel.external)
                return rel.target;
        }
        return {};
    }

private:
    QZipReader m_zip;
    mutable QHash<QString, QDomDocument> m_docs;
};

// --- Couleurs du thème --------------------------------------------------------------------------------
struct Theme {
    QHash<QString, QColor> scheme;              // dk1, lt1, accent1…
    QHash<QString, QString> map;                // bg1 → lt1, tx1 → dk1…
    QString majorFont;
    QString minorFont;
};

QColor schemeColor(const Theme &theme, QString name)
{
    if (theme.map.contains(name))
        name = theme.map.value(name);
    if (name == QLatin1String("phClr"))
        return {};
    return theme.scheme.value(name);
}

// Applique les modificateurs de couleur courants (luminosité, transparence).
QColor modified(QColor color, const QDomElement &e, double *alpha)
{
    double lumMod = 1.0;
    double lumOff = 0.0;
    for (const QDomElement &m : children(e)) {
        const double value = num(m, "val") / 100000.0;
        const QString name = m.localName();
        if (name == QLatin1String("alpha"))
            *alpha = value;
        else if (name == QLatin1String("lumMod"))
            lumMod = value;
        else if (name == QLatin1String("lumOff"))
            lumOff = value;
        else if (name == QLatin1String("shade"))
            color = QColor::fromRgbF(color.redF() * value, color.greenF() * value, color.blueF() * value);
        else if (name == QLatin1String("tint"))
            color = QColor::fromRgbF(1 - (1 - color.redF()) * value, 1 - (1 - color.greenF()) * value, 1 - (1 - color.blueF()) * value);
    }
    if (lumMod != 1.0 || lumOff != 0.0) {
        float h, s, l, a;
        color.getHslF(&h, &s, &l, &a);
        color = QColor::fromHslF(h, s, qBound(0.0, l * lumMod + lumOff, 1.0));
    }
    return color;
}

// Une couleur décrite dans un élément porteur (solidFill, gs, fillRef…). `alpha` reçoit sa transparence.
std::optional<QColor> colorIn(const QDomElement &holder, const Theme &theme, double *alpha = nullptr)
{
    double a = 1.0;
    for (const QDomElement &e : children(holder)) {
        const QString name = e.localName();
        QColor color;
        if (name == QLatin1String("srgbClr"))
            color = QColor(QLatin1Char('#') + e.attribute(QStringLiteral("val")));
        else if (name == QLatin1String("schemeClr"))
            color = schemeColor(theme, e.attribute(QStringLiteral("val")));
        else if (name == QLatin1String("sysClr"))
            color = QColor(QLatin1Char('#') + e.attribute(QStringLiteral("lastClr"), QStringLiteral("000000")));
        else if (name == QLatin1String("prstClr"))
            color = QColor(e.attribute(QStringLiteral("val")));
        else if (name == QLatin1String("scrgbClr"))
            color = QColor::fromRgbF(num(e, "r") / 100000.0, num(e, "g") / 100000.0, num(e, "b") / 100000.0);
        else
            continue;
        if (!color.isValid())
            return std::nullopt;
        color = modified(color, e, &a);
        if (alpha)
            *alpha = a;
        return color;
    }
    return std::nullopt;
}

QString hex(const QColor &color) { return color.name(QColor::HexRgb); }

// --- Géométrie ----------------------------------------------------------------------------------
// Transformation d'un groupe : coordonnées des enfants → coordonnées de la diapositive.
struct Frame {
    double ox = 0, oy = 0, sx = 1, sy = 1, cx = 0, cy = 0;
    QRectF map(const QRectF &r) const
    {
        return QRectF(ox + (r.x() - cx) * sx, oy + (r.y() - cy) * sy, r.width() * sx, r.height() * sy);
    }
};

struct Xfrm {
    bool present = false;
    QRectF rect;
    double rotation = 0;   // degrés
    bool flipped = false;
};

Xfrm readXfrm(const QDomElement &spPr)
{
    Xfrm x;
    const QDomElement xfrm = child(spPr, QStringLiteral("xfrm"));
    if (xfrm.isNull())
        return x;
    const QDomElement off = child(xfrm, QStringLiteral("off"));
    const QDomElement ext = child(xfrm, QStringLiteral("ext"));
    if (off.isNull() || ext.isNull())
        return x;
    x.present = true;
    x.rect = QRectF(num(off, "x"), num(off, "y"), num(ext, "cx"), num(ext, "cy"));
    x.rotation = num(xfrm, "rot") / 60000.0;
    x.flipped = xfrm.attribute(QStringLiteral("flipH")) == QLatin1String("1") || xfrm.attribute(QStringLiteral("flipV")) == QLatin1String("1");
    return x;
}

// --- Espaces réservés hérités (disposition, puis masque) -------------------------------------------
struct Placeholder {
    QString type;   // title, ctrTitle, subTitle, body, dt, ftr, sldNum… (vide : body)
    QString idx;
    bool present = false;
};

Placeholder placeholderOf(const QDomElement &shape)
{
    Placeholder ph;
    QDomElement nv;
    for (const QDomElement &e : children(shape)) {
        if (e.localName().startsWith(QLatin1String("nv")))
            nv = e;
    }
    const QDomElement element = path(nv, { QStringLiteral("nvPr"), QStringLiteral("ph") });
    if (element.isNull())
        return ph;
    ph.present = true;
    ph.type = element.attribute(QStringLiteral("type"), QStringLiteral("body"));
    ph.idx = element.attribute(QStringLiteral("idx"));
    return ph;
}

bool isTitle(const QString &type) { return type == QLatin1String("title") || type == QLatin1String("ctrTitle"); }

// Cherche dans un arbre de formes l'espace réservé correspondant (par idx, sinon par type).
QDomElement matchPlaceholder(const QDomElement &tree, const Placeholder &wanted)
{
    QDomElement byType;
    for (const QDomElement &shape : children(tree, QStringLiteral("sp"))) {
        const Placeholder ph = placeholderOf(shape);
        if (!ph.present)
            continue;
        if (!wanted.idx.isEmpty() && ph.idx == wanted.idx)
            return shape;
        const bool sameType = ph.type == wanted.type || (isTitle(ph.type) && isTitle(wanted.type))
            || (wanted.type == QLatin1String("subTitle") && ph.type == QLatin1String("body"));
        if (sameType && byType.isNull())
            byType = shape;
    }
    return byType;
}

// --- Style du texte --------------------------------------------------------------------------------
struct TextStyle {
    std::optional<double> sizePt;
    std::optional<bool> bold;
    std::optional<bool> italic;
    std::optional<QColor> color;
    std::optional<QString> font;
    std::optional<QString> align;
    std::optional<QString> bullet;   // caractère de puce, ou "" : aucune

    void fill(const TextStyle &other)
    {
        if (!sizePt) sizePt = other.sizePt;
        if (!bold) bold = other.bold;
        if (!italic) italic = other.italic;
        if (!color) color = other.color;
        if (!font) font = other.font;
        if (!align) align = other.align;
        if (!bullet) bullet = other.bullet;
    }
};

QString resolveFont(const QString &typeface, const Theme &theme)
{
    if (typeface == QLatin1String("+mj-lt"))
        return theme.majorFont;
    if (typeface == QLatin1String("+mn-lt"))
        return theme.minorFont;
    return typeface;
}

TextStyle runStyle(const QDomElement &rPr, const Theme &theme)
{
    TextStyle s;
    if (rPr.isNull())
        return s;
    if (rPr.hasAttribute(QStringLiteral("sz")))
        s.sizePt = num(rPr, "sz") / 100.0;
    if (rPr.hasAttribute(QStringLiteral("b")))
        s.bold = rPr.attribute(QStringLiteral("b")) == QLatin1String("1") || rPr.attribute(QStringLiteral("b")) == QLatin1String("true");
    if (rPr.hasAttribute(QStringLiteral("i")))
        s.italic = rPr.attribute(QStringLiteral("i")) == QLatin1String("1") || rPr.attribute(QStringLiteral("i")) == QLatin1String("true");
    const QDomElement fill = child(rPr, QStringLiteral("solidFill"));
    if (!fill.isNull()) {
        if (const auto color = colorIn(fill, theme))
            s.color = *color;
    }
    const QDomElement latin = child(rPr, QStringLiteral("latin"));
    if (!latin.isNull() && !latin.attribute(QStringLiteral("typeface")).isEmpty())
        s.font = resolveFont(latin.attribute(QStringLiteral("typeface")), theme);
    return s;
}

// Style d'un niveau de paragraphe (lvlNpPr) : alignement, puce, et propriétés par défaut des passages.
TextStyle levelStyle(const QDomElement &lvl, const Theme &theme)
{
    TextStyle s;
    if (lvl.isNull())
        return s;
    if (lvl.hasAttribute(QStringLiteral("algn")))
        s.align = lvl.attribute(QStringLiteral("algn"));
    if (!child(lvl, QStringLiteral("buNone")).isNull())
        s.bullet = QString();
    else if (const QDomElement bu = child(lvl, QStringLiteral("buChar")); !bu.isNull())
        s.bullet = bu.attribute(QStringLiteral("char"), QStringLiteral("•"));
    else if (!child(lvl, QStringLiteral("buAutoNum")).isNull())
        s.bullet = QStringLiteral("#");
    s.fill(runStyle(child(lvl, QStringLiteral("defRPr")), theme));
    return s;
}

QDomElement levelOf(const QDomElement &lstStyle, int level)
{
    return child(lstStyle, QStringLiteral("lvl%1pPr").arg(level + 1));
}

} // namespace

// =====================================================================================================

int PptxAnalysis::count(const QString &outcome) const
{
    int n = 0;
    for (const PptxReportLine &line : report)
        n += line.outcome == outcome ? 1 : 0;
    return n;
}

QVariantMap PptxAnalysis::toVariant() const
{
    QVariantList lines;
    for (const PptxReportLine &line : report)
        lines.append(QVariantMap { { QStringLiteral("slide"), line.slide }, { QStringLiteral("element"), line.element },
                                   { QStringLiteral("outcome"), line.outcome }, { QStringLiteral("detail"), line.detail } });
    QVariantList slideList;
    for (const PptxSlide &slide : slides)
        slideList.append(QVariantMap { { QStringLiteral("number"), slide.number }, { QStringLiteral("title"), slide.title },
                                       { QStringLiteral("hidden"), slide.hidden }, { QStringLiteral("hasNotes"), !slide.notes.isEmpty() },
                                       { QStringLiteral("objects"), int(slide.content.value(QStringLiteral("objects")).toArray().size()) } });
    return {
        { QStringLiteral("ok"), ok },
        { QStringLiteral("error"), error },
        { QStringLiteral("path"), path },
        { QStringLiteral("fileName"), fileName },
        { QStringLiteral("title"), title },
        { QStringLiteral("slideCount"), int(slides.size()) },
        { QStringLiteral("aspect"), aspectLabel },
        { QStringLiteral("mediaCount"), int(media.size()) },
        { QStringLiteral("kept"), count(QStringLiteral("kept")) },
        { QStringLiteral("converted"), count(QStringLiteral("converted")) },
        { QStringLiteral("fallback"), count(QStringLiteral("fallback")) },
        { QStringLiteral("ignored"), count(QStringLiteral("ignored")) },
        { QStringLiteral("report"), lines },
        { QStringLiteral("slides"), slideList },
    };
}

QByteArray PptxReader::part(const QString &file, const QString &zipPath)
{
    Package package(file);
    return package.readable() ? package.data(zipPath) : QByteArray();
}

PptxAnalysis PptxReader::analyze(const QString &file, const QStringList &installedFonts)
{
    PptxAnalysis result;
    result.path = file;
    result.fileName = QFileInfo(file).fileName();
    result.title = QFileInfo(file).completeBaseName();

    QFile raw(file);
    if (!raw.open(QIODevice::ReadOnly)) {
        result.error = tr("Fichier illisible : %1").arg(raw.errorString());
        return result;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(&raw);
    result.sha256 = QString::fromLatin1(hash.result().toHex());
    raw.close();

    Package package(file);
    if (!package.readable() || !package.has(QStringLiteral("[Content_Types].xml"))) {
        result.error = tr("Ce fichier n'est pas une présentation PowerPoint (.pptx) : son contenu n'est pas un paquet Office Open XML. "
                          "Un ancien fichier .ppt doit d'abord être enregistré au format .pptx.");
        return result;
    }
    const QString presentationPart = package.relOfType(QString(), QStringLiteral("officeDocument"));
    QString error;
    const QDomElement presentation = package.xml(presentationPart.isEmpty() ? QStringLiteral("ppt/presentation.xml") : presentationPart, &error);
    if (presentation.isNull() || presentation.localName() != QLatin1String("presentation")) {
        result.error = tr("Présentation introuvable dans le fichier : %1").arg(error.isEmpty() ? tr("ce n'est pas un document PowerPoint") : error);
        return result;
    }
    const QString pres = presentationPart.isEmpty() ? QStringLiteral("ppt/presentation.xml") : presentationPart;

    // Titre du document.
    if (const QDomElement core = package.xml(package.relOfType(QString(), QStringLiteral("core-properties"))); !core.isNull()) {
        const QString title = child(core, QStringLiteral("title")).text().trimmed();
        if (!title.isEmpty())
            result.title = title;
    }

    // Taille des diapositives, et leur place sur la scène 1920 × 1080.
    const QDomElement size = child(presentation, QStringLiteral("sldSz"));
    const double slideW = num(size, "cx", 12192000);
    const double slideH = num(size, "cy", 6858000);
    result.slideSizeInches = QSizeF(slideW / kEmuPerInch, slideH / kEmuPerInch);
    const double ratio = slideW / slideH;
    result.aspectLabel = std::abs(ratio - 16.0 / 9) < 0.02 ? QStringLiteral("16:9")
                       : (std::abs(ratio - 4.0 / 3) < 0.02 ? QStringLiteral("4:3")
                       : (std::abs(ratio - 16.0 / 10) < 0.02 ? QStringLiteral("16:10") : QString::number(ratio, 'f', 2) + QStringLiteral(":1")));
    const double scale = std::min(kStageWidth / slideW, kStageHeight / slideH);   // pixels de scène par EMU
    const QPointF origin((kStageWidth - slideW * scale) / 2, (kStageHeight - slideH * scale) / 2);
    const double pxPerPoint = kEmuPerPoint * scale;
    if (result.aspectLabel != QLatin1String("16:9"))
        result.report << PptxReportLine { 0, tr("Proportions"), QStringLiteral("converted"),
                                          tr("Diapositives au format %1 : centrées sur l'écran 16:9, le fond s'étend sur les bandes.").arg(result.aspectLabel) };

    const auto stageRect = [&](const QRectF &emu) {
        return QRectF((origin.x() + emu.x() * scale) / kStageWidth, (origin.y() + emu.y() * scale) / kStageHeight,
                      emu.width() * scale / kStageWidth, emu.height() * scale / kStageHeight);
    };

    QHash<QString, int> mediaIndex;
    const auto mediaRef = [&](const QString &zipPath, const QString &kind) {
        if (!mediaIndex.contains(zipPath)) {
            mediaIndex.insert(zipPath, int(result.media.size()));
            result.media << PptxMedia { zipPath, kind, QFileInfo(zipPath).fileName() };
        }
        return QString::fromLatin1(kMediaPrefix) + QString::number(mediaIndex.value(zipPath));
    };
    const QSet<QString> fonts(installedFonts.cbegin(), installedFonts.cend());
    QSet<QString> reportedFonts;

    // Diapositives, dans l'ordre de la présentation.
    const auto presRels = package.rels(pres);
    const QList<QDomElement> ids = children(child(presentation, QStringLiteral("sldIdLst")), QStringLiteral("sldId"));
    if (ids.isEmpty()) {
        result.error = tr("La présentation ne contient aucune diapositive.");
        return result;
    }

    int number = 0;
    for (const QDomElement &id : ids) {
        ++number;
        const QString slidePart = presRels.value(relAttr(id, QStringLiteral("id"))).target;
        QString slideError;
        const QDomElement sld = package.xml(slidePart, &slideError);
        if (sld.isNull()) {
            result.report << PptxReportLine { number, tr("Diapositive"), QStringLiteral("ignored"), tr("illisible : %1").arg(slideError) };
            continue;
        }
        const auto slideRels = package.rels(slidePart);
        const QString layoutPart = package.relOfType(slidePart, QStringLiteral("slideLayout"));
        const QString masterPart = package.relOfType(layoutPart, QStringLiteral("slideMaster"));
        const QDomElement layout = package.xml(layoutPart);
        const QDomElement master = package.xml(masterPart);

        // Thème et correspondance des couleurs du masque.
        Theme theme;
        if (const QDomElement themeRoot = package.xml(package.relOfType(masterPart, QStringLiteral("theme"))); !themeRoot.isNull()) {
            const QDomElement elements = child(themeRoot, QStringLiteral("themeElements"));
            for (const QDomElement &c : children(child(elements, QStringLiteral("clrScheme")))) {
                if (const auto color = colorIn(c, theme))
                    theme.scheme.insert(c.localName(), *color);
            }
            const QDomElement fontScheme = child(elements, QStringLiteral("fontScheme"));
            theme.majorFont = path(fontScheme, { QStringLiteral("majorFont"), QStringLiteral("latin") }).attribute(QStringLiteral("typeface"));
            theme.minorFont = path(fontScheme, { QStringLiteral("minorFont"), QStringLiteral("latin") }).attribute(QStringLiteral("typeface"));
        }
        const QDomElement clrMap = child(master, QStringLiteral("clrMap"));
        for (const QString &key : { QStringLiteral("bg1"), QStringLiteral("tx1"), QStringLiteral("bg2"), QStringLiteral("tx2") }) {
            if (clrMap.hasAttribute(key))
                theme.map.insert(key, clrMap.attribute(key));
        }
        const QDomElement txStyles = child(master, QStringLiteral("txStyles"));

        PptxSlide out;
        out.number = number;
        out.hidden = sld.attribute(QStringLiteral("show")) == QLatin1String("0");
        if (out.hidden)
            result.report << PptxReportLine { number, tr("Diapositive masquée"), QStringLiteral("converted"),
                                              tr("masquée dans PowerPoint : importée quand même, à vous de la garder ou non") };
        QJsonArray objects;
        const auto report = [&](const QString &element, const QString &outcome, const QString &detail) {
            result.report << PptxReportLine { number, element, outcome, detail };
        };

        // --- Fond : diapositive, sinon disposition, sinon masque ------------------------------------
        QJsonObject background { { QStringLiteral("type"), QStringLiteral("color") }, { QStringLiteral("color"), QStringLiteral("#ffffff") } };
        bool backgroundFound = false;
        for (const QDomElement &source : { sld, layout, master }) {
            const QDomElement bg = path(source, { QStringLiteral("cSld"), QStringLiteral("bg") });
            if (bg.isNull())
                continue;
            backgroundFound = true;
            const QDomElement bgPr = child(bg, QStringLiteral("bgPr"));
            const QDomElement bgRef = child(bg, QStringLiteral("bgRef"));
            if (const QDomElement solid = child(bgPr, QStringLiteral("solidFill")); !solid.isNull()) {
                if (const auto color = colorIn(solid, theme))
                    background.insert(QStringLiteral("color"), hex(*color));
                report(tr("Fond"), QStringLiteral("kept"), tr("couleur unie"));
            } else if (const QDomElement grad = child(bgPr, QStringLiteral("gradFill")); !grad.isNull()) {
                const QList<QDomElement> stops = children(child(grad, QStringLiteral("gsLst")), QStringLiteral("gs"));
                if (stops.size() >= 2) {
                    const auto from = colorIn(stops.first(), theme);
                    const auto to = colorIn(stops.last(), theme);
                    const double angle = num(child(grad, QStringLiteral("lin")), "ang", 5400000) / 60000.0;
                    const bool horizontal = std::abs(std::fmod(angle, 180.0)) < 45 || std::abs(std::fmod(angle, 180.0)) > 135;
                    background = { { QStringLiteral("type"), QStringLiteral("gradient") },
                                   { QStringLiteral("from"), hex(from.value_or(Qt::black)) }, { QStringLiteral("to"), hex(to.value_or(Qt::black)) },
                                   { QStringLiteral("direction"), horizontal ? QStringLiteral("horizontal") : QStringLiteral("vertical") } };
                    const bool exact = stops.size() == 2 && child(grad, QStringLiteral("path")).isNull()
                        && (std::abs(angle - 90) < 1 || std::abs(angle) < 1 || std::abs(angle - 270) < 1 || std::abs(angle - 180) < 1);
                    report(tr("Fond"), exact ? QStringLiteral("kept") : QStringLiteral("fallback"),
                           exact ? tr("dégradé linéaire") : tr("dégradé simplifié : deux couleurs, de haut en bas ou de gauche à droite"));
                } else {
                    report(tr("Fond"), QStringLiteral("fallback"), tr("dégradé à une seule couleur : remplacé par du blanc"));
                }
            } else if (const QDomElement blip = path(bgPr, { QStringLiteral("blipFill"), QStringLiteral("blip") }); !blip.isNull()) {
                const auto rels = source == sld ? slideRels : package.rels(source == layout ? layoutPart : masterPart);
                const Rel rel = rels.value(relAttr(blip, QStringLiteral("embed")));
                if (!rel.target.isEmpty() && !rel.external && QImageReader::supportedImageFormats().contains(QFileInfo(rel.target).suffix().toLower().toLatin1())) {
                    background = { { QStringLiteral("type"), QStringLiteral("media") }, { QStringLiteral("mediaId"), mediaRef(rel.target, QStringLiteral("image")) },
                                   { QStringLiteral("fit"), QStringLiteral("stretch") } };
                    report(tr("Fond"), QStringLiteral("kept"), tr("image"));
                } else {
                    report(tr("Fond"), QStringLiteral("ignored"), tr("image de fond illisible sur ce poste ou liée hors du fichier : remplacée par du blanc"));
                }
            } else if (!bgRef.isNull()) {
                if (const auto color = colorIn(bgRef, theme))
                    background.insert(QStringLiteral("color"), hex(*color));
                report(tr("Fond"), num(bgRef, "idx") > 1001 ? QStringLiteral("fallback") : QStringLiteral("kept"),
                       num(bgRef, "idx") > 1001 ? tr("style de fond du thème simplifié en couleur unie") : tr("couleur du thème"));
            } else {
                report(tr("Fond"), QStringLiteral("fallback"), tr("remplissage de fond non reconnu : blanc"));
            }
            break;
        }
        if (!backgroundFound)
            report(tr("Fond"), QStringLiteral("kept"), tr("blanc (aucun fond défini)"));

        // --- Formes ------------------------------------------------------------------------------------
        bool videoPlaced = false;
        std::function<void(const QDomElement &, const Frame &)> walk;

        const auto inheritedShape = [&](const Placeholder &ph) {
            QDomElement layoutShape = matchPlaceholder(path(layout, { QStringLiteral("cSld"), QStringLiteral("spTree") }), ph);
            QDomElement masterShape = matchPlaceholder(path(master, { QStringLiteral("cSld"), QStringLiteral("spTree") }), ph);
            return std::make_pair(layoutShape, masterShape);
        };

        const auto addText = [&](const QDomElement &shape, const QRectF &emu, const Placeholder &ph, const QString &name) {
            const QDomElement txBody = child(shape, QStringLiteral("txBody"));
            if (txBody.isNull())
                return;
            const auto [layoutShape, masterShape] = ph.present ? inheritedShape(ph) : std::make_pair(QDomElement(), QDomElement());
            const QDomElement masterLst = child(txStyles, ph.present ? (isTitle(ph.type) ? QStringLiteral("titleStyle") : QStringLiteral("bodyStyle"))
                                                                     : QStringLiteral("otherStyle"));
            const QDomElement bodyPr = child(txBody, QStringLiteral("bodyPr"));
            // Ancrage vertical, marges intérieures, réduction automatique.
            QString anchor = bodyPr.attribute(QStringLiteral("anchor"));
            for (const QDomElement &inherited : { layoutShape, masterShape }) {
                if (anchor.isEmpty())
                    anchor = path(inherited, { QStringLiteral("txBody"), QStringLiteral("bodyPr") }).attribute(QStringLiteral("anchor"));
            }
            const double fontScale = path(bodyPr, { QStringLiteral("normAutofit") }).isNull() ? 1.0
                                   : num(child(bodyPr, QStringLiteral("normAutofit")), "fontScale", 100000) / 100000.0;
            const double lIns = num(bodyPr, "lIns", 91440), rIns = num(bodyPr, "rIns", 91440);
            const double tIns = num(bodyPr, "tIns", 45720), bIns = num(bodyPr, "bIns", 45720);
            const QRectF inner(emu.x() + lIns, emu.y() + tIns, std::max(1.0, emu.width() - lIns - rIns), std::max(1.0, emu.height() - tIns - bIns));

            QStringList lines;
            TextStyle first;
            bool firstSet = false;
            bool mixed = false;
            bool bulletsConverted = false;
            bool numbered = false;
            int numberCounter = 0;
            for (const QDomElement &p : children(txBody, QStringLiteral("p"))) {
                const QDomElement pPr = child(p, QStringLiteral("pPr"));
                const int level = pPr.attribute(QStringLiteral("lvl"), QStringLiteral("0")).toInt();
                TextStyle paragraph = levelStyle(pPr, theme);
                paragraph.fill(levelStyle(levelOf(child(txBody, QStringLiteral("lstStyle")), level), theme));
                paragraph.fill(levelStyle(levelOf(path(layoutShape, { QStringLiteral("txBody"), QStringLiteral("lstStyle") }), level), theme));
                paragraph.fill(levelStyle(levelOf(path(masterShape, { QStringLiteral("txBody"), QStringLiteral("lstStyle") }), level), theme));
                paragraph.fill(levelStyle(levelOf(masterLst, level), theme));

                QString text;
                for (const QDomElement &r : children(p)) {
                    const QString kind = r.localName();
                    if (kind == QLatin1String("r") || kind == QLatin1String("fld")) {
                        const QString part = child(r, QStringLiteral("t")).text();
                        text += part;
                        if (part.trimmed().isEmpty())
                            continue;
                        TextStyle style = runStyle(child(r, QStringLiteral("rPr")), theme);
                        style.fill(paragraph);
                        if (!firstSet) {
                            first = style;
                            firstSet = true;
                        } else if (style.bold.value_or(false) != first.bold.value_or(false) || style.italic.value_or(false) != first.italic.value_or(false)
                                   || style.color.value_or(Qt::black) != first.color.value_or(Qt::black)
                                   || std::abs(style.sizePt.value_or(18) - first.sizePt.value_or(18)) > 0.5) {
                            mixed = true;
                        }
                        if (!child(path(r, { QStringLiteral("rPr") }), QStringLiteral("hlinkClick")).isNull())
                            report(name, QStringLiteral("converted"), tr("lien hypertexte : le texte est repris, le lien ne l'est pas"));
                    } else if (kind == QLatin1String("br")) {
                        text += QLatin1Char('\n');
                    }
                }
                if (!firstSet && !paragraph.color.has_value())
                    first.fill(paragraph);
                QString bullet = paragraph.bullet.value_or(QString());
                if (!ph.present || isTitle(ph.type) || ph.type == QLatin1String("subTitle") || ph.type == QLatin1String("ctrTitle"))
                    bullet = paragraph.bullet.has_value() && !pPr.isNull() && (!child(pPr, QStringLiteral("buChar")).isNull()
                                                                               || !child(pPr, QStringLiteral("buAutoNum")).isNull())
                             ? bullet : QString();
                if (!text.trimmed().isEmpty() && !bullet.isEmpty()) {
                    bulletsConverted = true;
                    if (bullet == QLatin1String("#")) {
                        numbered = true;
                        bullet = QString::number(++numberCounter) + QLatin1Char('.');
                    }
                    text = QString(level * 4, QLatin1Char(' ')) + bullet + QLatin1Char(' ') + text;
                }
                lines << text;
                if (!firstSet)
                    first.fill(paragraph);
            }
            while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
                lines.removeLast();
            const QString text = lines.join(QLatin1Char('\n'));
            if (text.trimmed().isEmpty())
                return;

            const QString align = first.align.value_or(QStringLiteral("l"));
            const QString font = first.font.value_or(theme.minorFont);
            QJsonObject object {
                { QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces) },
                { QStringLiteral("type"), QStringLiteral("text") },
                { QStringLiteral("role"), ph.present && isTitle(ph.type) ? QStringLiteral("title") : QStringLiteral("body") },
                { QStringLiteral("text"), text },
                { QStringLiteral("size"), qRound(first.sizePt.value_or(18) * fontScale * pxPerPoint) },
                { QStringLiteral("weight"), first.bold.value_or(false) ? 700 : 400 },
                { QStringLiteral("italic"), first.italic.value_or(false) },
                { QStringLiteral("color"), hex(first.color.value_or(Qt::black)) },
                { QStringLiteral("align"), align == QLatin1String("ctr") ? QStringLiteral("center") : (align == QLatin1String("r") ? QStringLiteral("right") : QStringLiteral("left")) },
                { QStringLiteral("valign"), anchor == QLatin1String("ctr") ? QStringLiteral("center") : (anchor == QLatin1String("b") ? QStringLiteral("bottom") : QStringLiteral("top")) },
                { QStringLiteral("lineHeight"), 1.1 },
                { QStringLiteral("shadow"), false },
            };
            if (!font.isEmpty())
                object.insert(QStringLiteral("font"), font);
            const QRectF r = stageRect(inner);
            object.insert(QStringLiteral("x"), r.x());
            object.insert(QStringLiteral("y"), r.y());
            object.insert(QStringLiteral("w"), r.width());
            object.insert(QStringLiteral("h"), r.height());
            objects.append(object);

            if (ph.present && isTitle(ph.type) && out.title.isEmpty())
                out.title = text.section(QLatin1Char('\n'), 0, 0).trimmed();
            QStringList notesOnText;
            if (bulletsConverted)
                notesOnText << (numbered ? tr("listes numérotées écrites en toutes lettres") : tr("puces écrites « • »"));
            if (fontScale < 1.0)
                notesOnText << tr("réduction automatique de PowerPoint appliquée (%1 %)").arg(qRound(fontScale * 100));
            report(name, mixed ? QStringLiteral("fallback") : (notesOnText.isEmpty() ? QStringLiteral("kept") : QStringLiteral("converted")),
                   mixed ? tr("mise en forme mixte (gras, couleur ou taille par endroits) simplifiée : tout le bloc prend le style de son début")
                         : (notesOnText.isEmpty() ? tr("texte modifiable") : tr("texte modifiable ; %1").arg(notesOnText.join(QStringLiteral(", ")))));
            if (!font.isEmpty() && !fonts.isEmpty() && !fonts.contains(font) && !reportedFonts.contains(font)) {
                reportedFonts.insert(font);
                report(tr("Police"), QStringLiteral("fallback"), tr("« %1 » n'est pas installée sur ce poste : une police voisine la remplace à l'affichage").arg(font));
            }
        };

        const auto shapeGeometry = [&](const QDomElement &shape, const Placeholder &ph, Xfrm *x) {
            *x = readXfrm(child(shape, QStringLiteral("spPr")));
            if (!x->present && ph.present) {
                const auto [layoutShape, masterShape] = inheritedShape(ph);
                *x = readXfrm(child(layoutShape, QStringLiteral("spPr")));
                if (!x->present)
                    *x = readXfrm(child(masterShape, QStringLiteral("spPr")));
            }
        };

        walk = [&](const QDomElement &tree, const Frame &frame) {
            for (const QDomElement &e : children(tree)) {
                const QString kind = e.localName();
                if (kind == QLatin1String("sp")) {
                    const Placeholder ph = placeholderOf(e);
                    if (ph.present && (ph.type == QLatin1String("dt") || ph.type == QLatin1String("ftr") || ph.type == QLatin1String("sldNum")))
                        continue;   // date, pied de page, numéro : propres à PowerPoint
                    Xfrm x;
                    shapeGeometry(e, ph, &x);
                    const QString name = ph.present ? (isTitle(ph.type) ? tr("Titre") : (ph.type == QLatin1String("subTitle") ? tr("Sous-titre") : tr("Texte")))
                                                    : path(e, { QStringLiteral("nvSpPr"), QStringLiteral("cNvPr") }).attribute(QStringLiteral("name"), tr("Forme"));
                    if (!x.present) {
                        report(name, QStringLiteral("ignored"), tr("position inconnue (ni sur la diapositive ni dans sa disposition)"));
                        continue;
                    }
                    const QRectF emu = frame.map(x.rect);
                    const QDomElement spPr = child(e, QStringLiteral("spPr"));
                    const QString geometry = child(spPr, QStringLiteral("prstGeom")).attribute(QStringLiteral("prst"),
                                                                                                child(spPr, QStringLiteral("custGeom")).isNull() ? QStringLiteral("rect") : QStringLiteral("custom"));
                    // Remplissage : celui de la forme, sinon celui de son style.
                    std::optional<QColor> fill;
                    double alpha = 1.0;
                    bool explicitNoFill = !child(spPr, QStringLiteral("noFill")).isNull();
                    if (const QDomElement solid = child(spPr, QStringLiteral("solidFill")); !solid.isNull())
                        fill = colorIn(solid, theme, &alpha);
                    else if (const QDomElement grad = child(spPr, QStringLiteral("gradFill")); !grad.isNull()) {
                        const QList<QDomElement> stops = children(child(grad, QStringLiteral("gsLst")), QStringLiteral("gs"));
                        if (!stops.isEmpty())
                            fill = colorIn(stops.first(), theme, &alpha);
                        report(name, QStringLiteral("fallback"), tr("remplissage dégradé d'une forme : couleur unie (sa première couleur)"));
                    } else if (!explicitNoFill && !ph.present) {
                        const QDomElement fillRef = path(e, { QStringLiteral("style"), QStringLiteral("fillRef") });
                        if (!fillRef.isNull() && num(fillRef, "idx") > 0)
                            fill = colorIn(fillRef, theme, &alpha);
                    }
                    if (fill) {
                        if (geometry == QLatin1String("rect") || geometry == QLatin1String("roundRect")) {
                            QJsonObject box { { QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces) },
                                              { QStringLiteral("type"), QStringLiteral("shape") }, { QStringLiteral("color"), hex(*fill) },
                                              { QStringLiteral("opacity"), alpha } };
                            if (geometry == QLatin1String("roundRect")) {
                                const double adj = path(spPr, { QStringLiteral("prstGeom"), QStringLiteral("avLst"), QStringLiteral("gd") }).isNull()
                                    ? 0.16667 : path(spPr, { QStringLiteral("prstGeom"), QStringLiteral("avLst"), QStringLiteral("gd") })
                                                    .attribute(QStringLiteral("fmla")).section(QLatin1Char(' '), 1).toDouble() / 100000.0;
                                box.insert(QStringLiteral("radius"), std::min(emu.width(), emu.height()) * scale * adj);
                            }
                            const QRectF r = stageRect(emu);
                            box.insert(QStringLiteral("x"), r.x());
                            box.insert(QStringLiteral("y"), r.y());
                            box.insert(QStringLiteral("w"), r.width());
                            box.insert(QStringLiteral("h"), r.height());
                            objects.append(box);
                            report(geometry == QLatin1String("roundRect") ? tr("Rectangle arrondi") : tr("Rectangle"), QStringLiteral("kept"),
                                   alpha < 1 ? tr("forme pleine, transparente à %1 %").arg(qRound((1 - alpha) * 100)) : tr("forme pleine"));
                        } else {
                            report(tr("Forme « %1 »").arg(geometry), QStringLiteral("ignored"),
                                   tr("Lyne ne dessine que des rectangles : la forme n'est pas reprise (son texte l'est). L'import aplati la garde."));
                        }
                    }
                    if (!child(spPr, QStringLiteral("ln")).isNull() && child(child(spPr, QStringLiteral("ln")), QStringLiteral("noFill")).isNull()
                        && !child(child(spPr, QStringLiteral("ln")), QStringLiteral("solidFill")).isNull())
                        report(name, QStringLiteral("fallback"), tr("contour de la forme non repris"));
                    if (!child(spPr, QStringLiteral("effectLst")).isNull() && child(spPr, QStringLiteral("effectLst")).hasChildNodes())
                        report(name, QStringLiteral("fallback"), tr("effets (ombre, lueur, reflet) non repris"));
                    if (std::abs(x.rotation) > 0.1 || x.flipped)
                        report(name, QStringLiteral("fallback"),
                               x.flipped ? tr("retournement non repris : l'objet est remis à l'endroit")
                                         : tr("rotation de %1° non reprise : l'objet est droit").arg(qRound(x.rotation)));
                    addText(e, emu, ph, name);
                } else if (kind == QLatin1String("pic")) {
                    Xfrm x = readXfrm(child(e, QStringLiteral("spPr")));
                    const Placeholder ph = placeholderOf(e);
                    if (!x.present && ph.present)
                        shapeGeometry(e, ph, &x);
                    if (!x.present) {
                        report(tr("Image"), QStringLiteral("ignored"), tr("position inconnue"));
                        continue;
                    }
                    const QRectF r = stageRect(frame.map(x.rect));
                    const QDomElement nvPr = path(e, { QStringLiteral("nvPicPr"), QStringLiteral("nvPr") });
                    const QDomElement videoFile = child(nvPr, QStringLiteral("videoFile"));
                    const QDomElement audioFile = child(nvPr, QStringLiteral("audioFile"));
                    const QDomElement embedded = descendant(nvPr, QStringLiteral("media"));   // p14:media
                    if (!videoFile.isNull() || !audioFile.isNull()) {
                        const bool audio = !audioFile.isNull();
                        Rel rel = slideRels.value(relAttr(embedded, QStringLiteral("embed")));
                        if (rel.target.isEmpty())
                            rel = slideRels.value(relAttr(audio ? audioFile : videoFile, QStringLiteral("link")));
                        if (audio) {
                            report(tr("Son"), QStringLiteral("ignored"), tr("un son intégré à une diapositive n'est pas repris ; importez-le dans les médias"));
                        } else if (rel.external || rel.target.isEmpty()) {
                            report(tr("Vidéo"), QStringLiteral("ignored"), tr("vidéo liée hors du fichier (%1) : non reprise").arg(rel.target));
                        } else if (videoPlaced) {
                            report(tr("Vidéo"), QStringLiteral("ignored"), tr("seconde vidéo sur la diapositive : le direct n'a qu'un lecteur"));
                        } else {
                            videoPlaced = true;
                            objects.append(QJsonObject {
                                { QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces) }, { QStringLiteral("type"), QStringLiteral("video") },
                                { QStringLiteral("mediaId"), mediaRef(rel.target, QStringLiteral("video")) }, { QStringLiteral("fit"), QStringLiteral("stretch") },
                                { QStringLiteral("loop"), false },
                                { QStringLiteral("x"), r.x() }, { QStringLiteral("y"), r.y() }, { QStringLiteral("w"), r.width() }, { QStringLiteral("h"), r.height() } });
                            report(tr("Vidéo"), QStringLiteral("kept"), tr("vidéo intégrée, lue à l'antenne (son décodage est testé à l'import)"));
                        }
                        continue;
                    }
                    const QDomElement blipFill = child(e, QStringLiteral("blipFill"));
                    const Rel rel = slideRels.value(relAttr(child(blipFill, QStringLiteral("blip")), QStringLiteral("embed")));
                    const QByteArray suffix = QFileInfo(rel.target).suffix().toLower().toLatin1();
                    if (rel.external || rel.target.isEmpty()) {
                        report(tr("Image"), QStringLiteral("ignored"), tr("image liée hors du fichier : non reprise"));
                        continue;
                    }
                    if (!QImageReader::supportedImageFormats().contains(suffix)) {
                        report(tr("Image"), QStringLiteral("ignored"),
                               tr("format « %1 » illisible sur ce poste (dessin vectoriel Windows) : non repris. L'import aplati la garde.").arg(QString::fromLatin1(suffix)));
                        continue;
                    }
                    objects.append(QJsonObject {
                        { QStringLiteral("id"), QUuid::createUuid().toString(QUuid::WithoutBraces) }, { QStringLiteral("type"), QStringLiteral("image") },
                        { QStringLiteral("mediaId"), mediaRef(rel.target, QStringLiteral("image")) }, { QStringLiteral("fit"), QStringLiteral("stretch") },
                        { QStringLiteral("x"), r.x() }, { QStringLiteral("y"), r.y() }, { QStringLiteral("w"), r.width() }, { QStringLiteral("h"), r.height() } });
                    const QDomElement crop = child(blipFill, QStringLiteral("srcRect"));
                    const bool cropped = !crop.isNull() && (crop.hasAttribute(QStringLiteral("l")) || crop.hasAttribute(QStringLiteral("t"))
                                                            || crop.hasAttribute(QStringLiteral("r")) || crop.hasAttribute(QStringLiteral("b")));
                    if (cropped)
                        report(tr("Image"), QStringLiteral("fallback"), tr("recadrage PowerPoint non repris : l'image entière occupe le cadre"));
                    else if (std::abs(x.rotation) > 0.1)
                        report(tr("Image"), QStringLiteral("fallback"), tr("rotation de %1° non reprise").arg(qRound(x.rotation)));
                    else
                        report(tr("Image"), QStringLiteral("kept"), tr("image, à sa place et à sa taille"));
                } else if (kind == QLatin1String("grpSp")) {
                    const QDomElement grpXfrm = path(e, { QStringLiteral("grpSpPr"), QStringLiteral("xfrm") });
                    Frame inner = frame;
                    if (!grpXfrm.isNull()) {
                        const QDomElement off = child(grpXfrm, QStringLiteral("off")), ext = child(grpXfrm, QStringLiteral("ext"));
                        const QDomElement chOff = child(grpXfrm, QStringLiteral("chOff")), chExt = child(grpXfrm, QStringLiteral("chExt"));
                        const double chW = num(chExt, "cx", num(ext, "cx", 1)), chH = num(chExt, "cy", num(ext, "cy", 1));
                        Frame local;
                        local.ox = num(off, "x");
                        local.oy = num(off, "y");
                        local.cx = num(chOff, "x");
                        local.cy = num(chOff, "y");
                        local.sx = chW > 0 ? num(ext, "cx") / chW : 1;
                        local.sy = chH > 0 ? num(ext, "cy") / chH : 1;
                        // Composition : d'abord le groupe, puis le cadre parent.
                        inner.ox = frame.ox + (local.ox - frame.cx) * frame.sx;
                        inner.oy = frame.oy + (local.oy - frame.cy) * frame.sy;
                        inner.sx = frame.sx * local.sx;
                        inner.sy = frame.sy * local.sy;
                        inner.cx = local.cx;
                        inner.cy = local.cy;
                    }
                    report(tr("Groupe"), QStringLiteral("converted"), tr("groupe défait : ses éléments sont repris un par un, à leur place"));
                    walk(e, inner);
                } else if (kind == QLatin1String("graphicFrame")) {
                    const QString uri = path(e, { QStringLiteral("graphic"), QStringLiteral("graphicData") }).attribute(QStringLiteral("uri"));
                    const QString what = uri.endsWith(QLatin1String("/table")) ? tr("Tableau")
                                       : (uri.endsWith(QLatin1String("/chart")) ? tr("Graphique")
                                       : (uri.contains(QLatin1String("diagram")) ? tr("SmartArt") : tr("Objet intégré")));
                    report(what, QStringLiteral("ignored"), tr("sans équivalent modifiable dans Lyne : non repris. L'import aplati le garde."));
                } else if (kind == QLatin1String("cxnSp")) {
                    report(tr("Trait ou connecteur"), QStringLiteral("ignored"), tr("non repris : Lyne ne dessine pas de traits"));
                } else if (kind == QLatin1String("AlternateContent")) {
                    // Contenu à double version : on lit la version de repli, la plus compatible.
                    const QDomElement fallback = child(e, QStringLiteral("Fallback"));
                    if (!fallback.isNull())
                        walk(fallback, frame);
                } else if (kind == QLatin1String("contentPart")) {
                    report(tr("Encre"), QStringLiteral("ignored"), tr("dessin à main levée : non repris"));
                }
            }
        };
        walk(path(sld, { QStringLiteral("cSld"), QStringLiteral("spTree") }), Frame());

        // --- Transition et animations ------------------------------------------------------------------
        QDomElement transition = child(sld, QStringLiteral("transition"));
        if (transition.isNull()) {
            const QDomElement alt = child(sld, QStringLiteral("AlternateContent"));
            transition = path(alt, { QStringLiteral("Fallback"), QStringLiteral("transition") });
        }
        if (!transition.isNull()) {
            const QList<QDomElement> effect = children(transition);
            const QString type = effect.isEmpty() ? QString() : effect.first().localName();
            const QString speed = transition.attribute(QStringLiteral("spd"), QStringLiteral("fast"));
            const int duration = transition.hasAttribute(QStringLiteral("dur")) ? transition.attribute(QStringLiteral("dur")).toInt()
                                                                              : (speed == QLatin1String("slow") ? 1000 : (speed == QLatin1String("med") ? 750 : 500));
            if (type == QLatin1String("fade") || type == QLatin1String("dissolve")) {
                out.content.insert(QStringLiteral("transition"), QJsonObject { { QStringLiteral("type"), QStringLiteral("fade") },
                                                                               { QStringLiteral("durationMs"), qBound(100, duration, 3000) } });
                report(tr("Transition"), type == QLatin1String("fade") ? QStringLiteral("kept") : QStringLiteral("converted"),
                       type == QLatin1String("fade") ? tr("fondu") : tr("« dissolution » rendue en fondu"));
            } else if (!type.isEmpty()) {
                report(tr("Transition"), QStringLiteral("converted"), tr("transition « %1 » remplacée par un passage direct").arg(type));
            }
        }
        const QDomElement timing = child(sld, QStringLiteral("timing"));
        if (!timing.isNull()) {
            int effects = 0;
            std::function<void(const QDomElement &)> countEffects = [&](const QDomElement &node) {
                for (const QDomElement &c : children(node)) {
                    if (c.localName() == QLatin1String("cTn") && c.hasAttribute(QStringLiteral("presetClass")))
                        ++effects;
                    countEffects(c);
                }
            };
            countEffects(timing);
            if (effects > 0)
                report(tr("Animations"), QStringLiteral("ignored"),
                       (effects > 1 ? tr("%1 animations PowerPoint non reprises") : tr("%1 animation PowerPoint non reprise")).arg(effects)
                           + tr(" : tout apparaît d'emblée. Les titres animés de Lyne se règlent dans l'inspecteur."));
        }

        // --- Notes -------------------------------------------------------------------------------------
        const QString notesPart = package.relOfType(slidePart, QStringLiteral("notesSlide"));
        if (!notesPart.isEmpty()) {
            const QDomElement notesRoot = package.xml(notesPart);
            for (const QDomElement &shape : children(path(notesRoot, { QStringLiteral("cSld"), QStringLiteral("spTree") }), QStringLiteral("sp"))) {
                const Placeholder ph = placeholderOf(shape);
                if (!ph.present || ph.type != QLatin1String("body"))
                    continue;
                QStringList paragraphs;
                for (const QDomElement &p : children(child(shape, QStringLiteral("txBody")), QStringLiteral("p"))) {
                    QString text;
                    for (const QDomElement &r : children(p)) {
                        if (r.localName() == QLatin1String("r") || r.localName() == QLatin1String("fld"))
                            text += child(r, QStringLiteral("t")).text();
                        else if (r.localName() == QLatin1String("br"))
                            text += QLatin1Char('\n');
                    }
                    paragraphs << text;
                }
                out.notes = paragraphs.join(QLatin1Char('\n')).trimmed();
            }
            if (!out.notes.isEmpty())
                report(tr("Notes"), QStringLiteral("kept"), tr("notes de l'orateur → notes de scène (retour scène)"));
        }

        if (out.title.isEmpty())
            out.title = tr("Diapositive %1").arg(number);
        out.content.insert(QStringLiteral("layout"), QStringLiteral("blank"));
        out.content.insert(QStringLiteral("background"), background);
        out.content.insert(QStringLiteral("objects"), objects);
        result.slides << out;
    }

    result.ok = !result.slides.isEmpty();
    if (!result.ok && result.error.isEmpty())
        result.error = tr("Aucune diapositive n'a pu être lue.");
    return result;
}

} // namespace lyne
