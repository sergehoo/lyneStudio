#pragma once

#include "data/Model.h"

#include <QVariantMap>

namespace lyne {

// Modèles de titres de Lyne : paroles, sous-titres, bandeaux, annonces, versets,
// compte à rebours, bumper, ouverture de prédication. Chacun est une diapositive
// décrite avec les mêmes objets que toutes les autres (texte, forme, compte à
// rebours), placés, stylés et animés : rien qu'un opérateur ne puisse ensuite
// retoucher dans l'inspecteur. Ce sont des compositions originales de Lyne ; ils
// ne contiennent ni police ni image tierce, et leurs textes d'exemple sont inventés.
struct TitleField {
    QString key;
    QString label;
    QString sample;      // texte d'exemple, montré dans l'aperçu tant que le champ est vide
    bool multiline = false;
};

struct TitleTemplate {
    QString id;
    QString name;
    QString category;    // lyrics, subtitle, lower-third, announcement, scripture, countdown, bumper, sermon
    QString description;
    QList<TitleField> fields;
};

const QList<TitleTemplate> &titleTemplates();
const TitleTemplate *titleTemplate(const QString &id);
QString titleCategoryLabel(const QString &category);

// Fabrique l'élément de déroulé d'un modèle. Un champ laissé vide prend son texte d'exemple si
// `samples` est vrai (aperçu), sinon son objet est simplement omis. Élément sans diapositive si le
// modèle est inconnu.
ServiceItem buildTitleItem(const QString &templateId, const QVariantMap &values, bool samples = false);

} // namespace lyne
