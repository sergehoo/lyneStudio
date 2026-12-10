#include "core/TextUtils.h"

namespace lyne {

QString normalizeForSearch(const QString &text)
{
    const QString decomposed = text.normalized(QString::NormalizationForm_KD);
    QString result;
    result.reserve(decomposed.size());

    bool pendingSpace = false;
    for (const QChar c : decomposed) {
        const QChar::Category category = c.category();
        if (category == QChar::Mark_NonSpacing || category == QChar::Mark_SpacingCombining
            || category == QChar::Mark_Enclosing)
            continue;  // accent détaché par la décomposition

        if (c.isLetterOrNumber()) {
            if (pendingSpace && !result.isEmpty())
                result.append(QLatin1Char(' '));
            pendingSpace = false;
            // Ligatures et lettres que la décomposition Unicode laisse entières.
            switch (c.toLower().unicode()) {
            case 0x0153:  // œ
                result.append(QStringLiteral("oe"));
                break;
            case 0x00E6:  // æ
                result.append(QStringLiteral("ae"));
                break;
            case 0x00DF:  // ß
                result.append(QStringLiteral("ss"));
                break;
            default:
                result.append(c.toLower());
            }
        } else {
            pendingSpace = true;
        }
    }
    return result;
}

QString escapeLike(const QString &text)
{
    QString escaped = text;
    escaped.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    escaped.replace(QLatin1Char('%'), QStringLiteral("\\%"));
    escaped.replace(QLatin1Char('_'), QStringLiteral("\\_"));
    return escaped;
}

} // namespace lyne
