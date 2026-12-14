#include "media/BackgroundTemplates.h"

#include <QCoreApplication>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QRandomGenerator>

#include <cmath>

namespace lyne {

namespace {

QString tr(const char *text)
{
    return QCoreApplication::translate("lyne::BackgroundTemplates", text);
}

QColor rgba(const char *hex, double alpha = 1.0)
{
    QColor color(QString::fromLatin1(hex));
    color.setAlphaF(alpha);
    return color;
}

// Dégradé linéaire sur tout le cadre, de `from` (0..1) à `to`, avec ses arrêts.
void wash(QPainter &p, const QRectF &r, QPointF from, QPointF to, const QList<QPair<double, QColor>> &stops)
{
    QLinearGradient g(QPointF(r.width() * from.x(), r.height() * from.y()), QPointF(r.width() * to.x(), r.height() * to.y()));
    for (const auto &[at, color] : stops)
        g.setColorAt(at, color);
    p.fillRect(r, g);
}

// Halo de lumière doux : une couleur qui s'efface vers l'extérieur (centre et rayon relatifs au cadre).
void glow(QPainter &p, const QRectF &r, double cx, double cy, double radius, const QColor &color)
{
    const double R = radius * std::max(r.width(), r.height());
    QRadialGradient g(QPointF(r.width() * cx, r.height() * cy), R);
    QColor clear = color;
    clear.setAlphaF(0.0);
    QColor mid = color;
    mid.setAlphaF(color.alphaF() * 0.45);
    g.setColorAt(0.0, color);
    g.setColorAt(0.45, mid);
    g.setColorAt(1.0, clear);
    p.fillRect(r, g);
}

// Bords assombris : le regard va au centre, le texte ressort.
void vignette(QPainter &p, const QRectF &r, double strength)
{
    QRadialGradient g(r.center(), std::hypot(r.width(), r.height()) * 0.62);
    g.setColorAt(0.55, QColor(0, 0, 0, 0));
    g.setColorAt(1.0, QColor(0, 0, 0, int(255 * strength)));
    p.fillRect(r, g);
}

// Grain fin, toujours le même pour un fond donné (pas de scintillement d'une image à l'autre).
void grain(QImage &image, quint32 seed, int amount)
{
    QRandomGenerator random(seed);
    for (int y = 0; y < image.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x) {
            const int d = int(random.bounded(2 * amount + 1)) - amount;
            const QRgb c = line[x];
            line[x] = qRgb(qBound(0, qRed(c) + d, 255), qBound(0, qGreen(c) + d, 255), qBound(0, qBlue(c) + d, 255));
        }
    }
}

// Disques flous de lumière (bokeh), tirés au sort une fois pour toutes.
void bokeh(QPainter &p, const QRectF &r, quint32 seed, int count, const QList<QColor> &colors)
{
    QRandomGenerator random(seed);
    const double unit = r.width() / 1920.0;
    for (int i = 0; i < count; ++i) {
        const QPointF c(random.bounded(r.width()), random.bounded(r.height()));
        const double radius = (18 + random.bounded(90.0)) * unit;
        QColor color = colors.at(int(random.bounded(int(colors.size()))));
        color.setAlphaF(0.06 + random.bounded(0.22));
        QRadialGradient g(c, radius);
        QColor edge = color;
        edge.setAlphaF(color.alphaF() * 0.7);
        QColor clear = color;
        clear.setAlphaF(0.0);
        g.setColorAt(0.0, color);
        g.setColorAt(0.82, edge);
        g.setColorAt(1.0, clear);
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawEllipse(c, radius, radius);
    }
}

} // namespace

const QList<BackgroundTemplate> &backgroundTemplates()
{
    static const QList<BackgroundTemplate> list {
        { QStringLiteral("aurore"), tr("Aurore"), tr("Dégradés"), false },
        { QStringLiteral("ocean"), tr("Océan profond"), tr("Dégradés"), false },
        { QStringLiteral("foret"), tr("Forêt"), tr("Dégradés"), false },
        { QStringLiteral("ardoise"), tr("Ardoise"), tr("Dégradés"), false },
        { QStringLiteral("braise"), tr("Braise"), tr("Dégradés"), false },
        { QStringLiteral("minuit"), tr("Minuit"), tr("Lumière"), false },
        { QStringLiteral("bokeh-dore"), tr("Lumières dorées"), tr("Lumière"), false },
        { QStringLiteral("rayons"), tr("Rayons"), tr("Lumière"), false },
        { QStringLiteral("lignes"), tr("Lignes"), tr("Géométrie"), false },
        { QStringLiteral("maillage"), tr("Facettes"), tr("Géométrie"), false },
        { QStringLiteral("vagues"), tr("Vagues"), tr("Géométrie"), false },
        { QStringLiteral("cercles"), tr("Cercles"), tr("Géométrie"), false },
        { QStringLiteral("papier"), tr("Papier"), tr("Clairs"), true },
        { QStringLiteral("brume"), tr("Brume pastel"), tr("Clairs"), true },
    };
    return list;
}

const BackgroundTemplate *backgroundTemplate(const QString &id)
{
    for (const BackgroundTemplate &entry : backgroundTemplates()) {
        if (entry.id == id)
            return &entry;
    }
    return nullptr;
}

QImage renderBackground(const QString &id, const QSize &size)
{
    if (!backgroundTemplate(id) || size.isEmpty())
        return {};
    QImage image(size, QImage::Format_RGB32);
    image.fill(Qt::black);
    const QRectF r(QPointF(0, 0), QSizeF(size));
    const quint32 seed = qHash(id);
    const double unit = r.width() / 1920.0;
    int grainAmount = 0;
    {
        QPainter p(&image);
        p.setRenderHint(QPainter::Antialiasing);
        if (id == QLatin1String("aurore")) {
            wash(p, r, { 0, 0 }, { 1, 1 }, { { 0, rgba("#24104f") }, { 0.55, rgba("#6b2a6e") }, { 1, rgba("#d8674f") } });
            glow(p, r, 0.82, 0.18, 0.55, rgba("#ff8fb3", 0.55));
            glow(p, r, 0.12, 0.88, 0.65, rgba("#5b3bd6", 0.55));
            vignette(p, r, 0.35);
            grainAmount = 3;
        } else if (id == QLatin1String("ocean")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#073247") }, { 1, rgba("#020d16") } });
            glow(p, r, 0.25, 0.28, 0.65, rgba("#14b8a6", 0.40));
            glow(p, r, 0.85, 0.80, 0.55, rgba("#1d4ed8", 0.45));
            vignette(p, r, 0.40);
            grainAmount = 3;
        } else if (id == QLatin1String("foret")) {
            wash(p, r, { 0, 0 }, { 0.3, 1 }, { { 0, rgba("#123524") }, { 1, rgba("#050f09") } });
            glow(p, r, 0.72, 0.22, 0.60, rgba("#c8d66a", 0.30));
            glow(p, r, 0.18, 0.75, 0.55, rgba("#1f7a4d", 0.40));
            vignette(p, r, 0.40);
            grainAmount = 3;
        } else if (id == QLatin1String("ardoise")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#30363f") }, { 1, rgba("#14171c") } });
            glow(p, r, 0.5, 0.42, 0.60, rgba("#4b5563", 0.35));
            vignette(p, r, 0.45);
            grainAmount = 5;
        } else if (id == QLatin1String("braise")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#120604") }, { 1, rgba("#2a0c05") } });
            glow(p, r, 0.50, 1.08, 0.80, rgba("#f97316", 0.75));
            glow(p, r, 0.15, 0.95, 0.50, rgba("#dc2626", 0.45));
            glow(p, r, 0.88, 0.90, 0.40, rgba("#f2a31b", 0.40));
            vignette(p, r, 0.30);
            grainAmount = 3;
        } else if (id == QLatin1String("minuit")) {
            wash(p, r, { 0, 0 }, { 1, 1 }, { { 0, rgba("#050a1a") }, { 1, rgba("#0d1d42") } });
            glow(p, r, 0.70, 0.35, 0.55, rgba("#2563eb", 0.30));
            bokeh(p, r, seed, 46, { rgba("#60a5fa"), rgba("#22d3ee"), rgba("#a5b4fc") });
            vignette(p, r, 0.45);
        } else if (id == QLatin1String("bokeh-dore")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#1d130a") }, { 1, rgba("#090503") } });
            glow(p, r, 0.55, 0.45, 0.60, rgba("#b45309", 0.35));
            bokeh(p, r, seed, 60, { rgba("#fbbf24"), rgba("#f59e0b"), rgba("#fde68a"), rgba("#fb923c") });
            vignette(p, r, 0.45);
        } else if (id == QLatin1String("rayons")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#11214a") }, { 1, rgba("#02050d") } });
            const QPointF origin(r.width() * 0.5, -r.height() * 0.15);
            for (int i = 0; i < 11; ++i) {
                const double angle = (-55 + i * 11.0) * M_PI / 180.0;
                const double spread = (2.2 + (i % 3)) * M_PI / 180.0;
                const double length = r.height() * 1.6;
                QPainterPath beam;
                beam.moveTo(origin);
                beam.lineTo(origin + QPointF(std::sin(angle - spread) * length, std::cos(angle - spread) * length));
                beam.lineTo(origin + QPointF(std::sin(angle + spread) * length, std::cos(angle + spread) * length));
                beam.closeSubpath();
                QLinearGradient g(origin, QPointF(r.width() * 0.5, r.height()));
                g.setColorAt(0, rgba("#ffffff", 0.16));
                g.setColorAt(1, rgba("#ffffff", 0.0));
                p.fillPath(beam, g);
            }
            glow(p, r, 0.5, 0.0, 0.45, rgba("#93c5fd", 0.45));
            vignette(p, r, 0.35);
            grainAmount = 2;
        } else if (id == QLatin1String("lignes")) {
            wash(p, r, { 0, 0 }, { 1, 1 }, { { 0, rgba("#0f172a") }, { 1, rgba("#1f2937") } });
            p.setPen(QPen(rgba("#ffffff", 0.085), 1.6 * unit));
            for (double x = -r.height(); x < r.width(); x += 26 * unit)
                p.drawLine(QPointF(x, r.height()), QPointF(x + r.height(), 0));
            glow(p, r, 0.92, 0.10, 0.45, rgba("#f2a31b", 0.35));
            glow(p, r, 0.05, 0.95, 0.45, rgba("#3b82f6", 0.25));
            vignette(p, r, 0.35);
        } else if (id == QLatin1String("maillage")) {
            // Facettes : une grille de points décalés, chaque triangle teinté le long d'un dégradé indigo → violet.
            QRandomGenerator random(seed);
            const int cols = 12, rows = 7;
            QList<QPointF> points;
            for (int y = 0; y <= rows; ++y) {
                for (int x = 0; x <= cols; ++x) {
                    const bool edge = x == 0 || y == 0 || x == cols || y == rows;
                    const double jx = edge ? 0 : (random.bounded(0.7) - 0.35);
                    const double jy = edge ? 0 : (random.bounded(0.7) - 0.35);
                    points << QPointF((x + jx) * r.width() / cols, (y + jy) * r.height() / rows);
                }
            }
            const QColor a = rgba("#1e1b4b"), b = rgba("#6d28d9"), c = rgba("#0e7490");
            const auto tint = [&](const QPointF &centre) {
                const double t = std::clamp(centre.x() / r.width() * 0.7 + centre.y() / r.height() * 0.3, 0.0, 1.0);
                const QColor from = t < 0.5 ? a : b, to = t < 0.5 ? b : c;
                const double u = t < 0.5 ? t * 2 : (t - 0.5) * 2;
                const double shade = 0.82 + random.bounded(0.30);
                return QColor::fromRgbF(std::min(1.0, (from.redF() + (to.redF() - from.redF()) * u) * shade),
                                        std::min(1.0, (from.greenF() + (to.greenF() - from.greenF()) * u) * shade),
                                        std::min(1.0, (from.blueF() + (to.blueF() - from.blueF()) * u) * shade));
            };
            p.setPen(Qt::NoPen);
            for (int y = 0; y < rows; ++y) {
                for (int x = 0; x < cols; ++x) {
                    const QPointF p00 = points[y * (cols + 1) + x], p10 = points[y * (cols + 1) + x + 1];
                    const QPointF p01 = points[(y + 1) * (cols + 1) + x], p11 = points[(y + 1) * (cols + 1) + x + 1];
                    const QPolygonF one { p00, p10, p11 }, two { p00, p11, p01 };
                    p.setBrush(tint((p00 + p10 + p11) / 3));
                    p.drawPolygon(one);
                    p.setBrush(tint((p00 + p11 + p01) / 3));
                    p.drawPolygon(two);
                }
            }
            vignette(p, r, 0.50);
        } else if (id == QLatin1String("vagues")) {
            wash(p, r, { 0, 0 }, { 0, 1 }, { { 0, rgba("#0b1026") }, { 1, rgba("#050814") } });
            const QList<QColor> colors { rgba("#1d4ed8", 0.30), rgba("#2563eb", 0.28), rgba("#0891b2", 0.28),
                                         rgba("#06b6d4", 0.24), rgba("#67e8f9", 0.16) };
            for (int i = 0; i < colors.size(); ++i) {
                const double base = r.height() * (0.52 + i * 0.09);
                const double amplitude = r.height() * (0.06 - i * 0.006);
                const double phase = i * 1.3;
                QPainterPath wave;
                wave.moveTo(0, r.height());
                for (int x = 0; x <= 96; ++x) {
                    const double fx = x / 96.0;
                    wave.lineTo(fx * r.width(), base + std::sin(fx * 2 * M_PI * 1.2 + phase) * amplitude);
                }
                wave.lineTo(r.width(), r.height());
                wave.closeSubpath();
                p.fillPath(wave, colors.at(i));
            }
            glow(p, r, 0.25, 0.20, 0.45, rgba("#3b82f6", 0.25));
            vignette(p, r, 0.35);
        } else if (id == QLatin1String("cercles")) {
            wash(p, r, { 0, 0 }, { 1, 1 }, { { 0, rgba("#14181f") }, { 1, rgba("#050608") } });
            const QPointF centre(r.width() * 0.78, r.height() * 0.5);
            p.setBrush(Qt::NoBrush);
            for (int i = 1; i <= 14; ++i) {
                p.setPen(QPen(rgba("#ffffff", 0.13 - i * 0.006), 2.2 * unit));
                p.drawEllipse(centre, i * 70 * unit, i * 70 * unit);
            }
            p.setPen(QPen(rgba("#f2a31b", 0.55), 4 * unit));
            p.drawArc(QRectF(centre - QPointF(350 * unit, 350 * unit), QSizeF(700 * unit, 700 * unit)), 30 * 16, 110 * 16);
            glow(p, r, 0.78, 0.5, 0.35, rgba("#f2a31b", 0.12));
            vignette(p, r, 0.40);
        } else if (id == QLatin1String("papier")) {
            wash(p, r, { 0, 0 }, { 0.4, 1 }, { { 0, rgba("#fcfaf4") }, { 1, rgba("#ece3d0") } });
            glow(p, r, 0.15, 0.10, 0.55, rgba("#fff7e0", 0.65));
            glow(p, r, 0.90, 0.95, 0.50, rgba("#d9c7a3", 0.35));
            grainAmount = 6;
        } else if (id == QLatin1String("brume")) {
            wash(p, r, { 0, 0 }, { 1, 1 }, { { 0, rgba("#f6f1ff") }, { 1, rgba("#eef6ff") } });
            glow(p, r, 0.20, 0.25, 0.55, rgba("#f9a8d4", 0.55));
            glow(p, r, 0.80, 0.30, 0.55, rgba("#93c5fd", 0.55));
            glow(p, r, 0.55, 0.95, 0.60, rgba("#fed7aa", 0.60));
            grainAmount = 2;
        }
    }
    if (grainAmount > 0)
        grain(image, seed, grainAmount);
    return image;
}

QImage BackgroundTemplateProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize)
{
    const QSize wanted = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(384, 216);
    QImage image = renderBackground(id, wanted);
    if (size)
        *size = image.size();
    return image;
}

} // namespace lyne
