// La bande défilante : la position de chaque message se déduit de la distance parcourue, sans saut, et une
// nouvelle liste part à la fin du passage en cours.

#include "presentation/Ticker.h"

#include <QtTest>

using namespace lyne;

namespace {
const double kWidth = 1920;
const double kGap = 120;

const Ticker::Piece *bySeq(const QList<Ticker::Piece> &pieces, int seq)
{
    for (const Ticker::Piece &piece : pieces) {
        if (piece.seq == seq)
            return &piece;
    }
    return nullptr;
}
} // namespace

class TickerTest : public QObject
{
    Q_OBJECT

private slots:
    void theTrainEntersFromTheRightAndMovesExactlyWithTheDistance()
    {
        const QList<double> widths { 800, 500 };
        QVERIFY(Ticker::pieces(0, kWidth, kGap, widths).isEmpty());                 // au départ, rien n'est encore entré
        const QList<Ticker::Piece> early = Ticker::pieces(100, kWidth, kGap, widths);
        QCOMPARE(early.size(), 1);
        QCOMPARE(early.at(0).seq, 0);
        QCOMPARE(early.at(0).x, kWidth - 100);
        // Chaque message avance exactement de la distance parcourue, image après image : aucun saut.
        for (double distance = 100; distance < 9000; distance += 7.3) {
            const QList<Ticker::Piece> now = Ticker::pieces(distance, kWidth, kGap, widths);
            const QList<Ticker::Piece> next = Ticker::pieces(distance + 7.3, kWidth, kGap, widths);
            for (const Ticker::Piece &piece : now) {
                if (const Ticker::Piece *later = bySeq(next, piece.seq))
                    QVERIFY2(qAbs((piece.x - later->x) - 7.3) < 1e-6, qPrintable(QString::number(distance)));
            }
            // Un message qui entre le fait par le bord droit.
            for (const Ticker::Piece &piece : next) {
                if (!bySeq(now, piece.seq))
                    QVERIFY2(piece.x > kWidth - 7.4, qPrintable(QString("seq %1 x %2").arg(piece.seq).arg(piece.x)));
            }
            for (const Ticker::Piece &piece : now)
                QVERIFY(piece.x < kWidth && piece.x + piece.width > 0);
        }
        // Le train boucle : après un cycle complet (800+120+500+120), les mêmes positions reviennent.
        const QList<Ticker::Piece> a = Ticker::pieces(3000, kWidth, kGap, widths);
        const QList<Ticker::Piece> b = Ticker::pieces(3000 + 1540, kWidth, kGap, widths);
        QCOMPARE(a.size(), b.size());
        for (qsizetype i = 0; i < a.size(); ++i) {
            QCOMPARE(a.at(i).x, b.at(i).x);
            QCOMPARE(a.at(i).index, b.at(i).index);
            QCOMPARE(b.at(i).seq, a.at(i).seq + 2);
        }
    }

    void aNewListStartsAfterTheCurrentPassWithoutAJump()
    {
        const QList<double> before { 700, 900 };       // cycle : 700+120+900+120 = 1840
        const QList<double> after { 400 };
        const double switchAt = 2500;                  // en plein deuxième passage
        QCOMPARE(Ticker::switchOrigin(switchAt, before, kGap), 3680.0);
        // Juste avant le changement, l'ancien train ; juste après, les mêmes messages aux mêmes places.
        const QList<Ticker::Piece> old = Ticker::pieces(switchAt, kWidth, kGap, before);
        const QList<Ticker::Piece> now = Ticker::pieces(switchAt, kWidth, kGap, after, before, switchAt);
        QCOMPARE(now.size(), old.size());
        for (qsizetype i = 0; i < old.size(); ++i) {
            QCOMPARE(now.at(i).x, old.at(i).x);
            QCOMPARE(now.at(i).epoch, -1);
        }
        // Le premier message de la nouvelle liste entre par la droite, juste derrière le dernier de l'ancienne.
        const QList<Ticker::Piece> later = Ticker::pieces(3700, kWidth, kGap, after, before, switchAt);
        const Ticker::Piece *fresh = nullptr;
        for (const Ticker::Piece &piece : later) {
            if (piece.epoch == 0)
                fresh = &piece;
        }
        QVERIFY(fresh);
        QCOMPARE(fresh->x, kWidth - 20);
        QCOMPARE(fresh->index, 0);
        // Pendant tout le passage, aucun message ne saute.
        for (double distance = switchAt; distance < 9000; distance += 5) {
            const QList<Ticker::Piece> a = Ticker::pieces(distance, kWidth, kGap, after, before, switchAt);
            const QList<Ticker::Piece> b = Ticker::pieces(distance + 5, kWidth, kGap, after, before, switchAt);
            for (const Ticker::Piece &piece : a) {
                if (const Ticker::Piece *next = bySeq(b, piece.seq))
                    QVERIFY2(qAbs((piece.x - next->x) - 5) < 1e-6, qPrintable(QString::number(distance)));
            }
        }
        // Liste vide : rien à l'écran.
        QVERIFY(Ticker::pieces(5000, kWidth, kGap, {}).isEmpty());
    }
};

QTEST_MAIN(TickerTest)
#include "tst_ticker.moc"
