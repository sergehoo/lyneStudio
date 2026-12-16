# Utiliser Lyne Studio en régie

Guide de l'opérateur. Il décrit ce que font réellement les commandes ; ce qui n'existe pas est grisé dans l'application, avec la raison.

## La fenêtre de régie

De gauche à droite, six zones toujours au même endroit, nommées en capitales :

| Zone | Ce qu'on y fait |
| --- | --- |
| **Bibliothèque** | Ce qu'on peut ajouter au déroulé : services, chants, Bible, médias, annonces, thèmes, périphériques |
| **Déroulé** | L'ordre de passage : sections et éléments |
| **Édition** | Les diapositives de l'élément choisi. Le même emplacement devient l'**espace Bible** quand on le demande |
| **Cadre de sortie** (AU PROGRAMME / EN DIRECT) | L'image que la sortie choisie affiche réellement — Assemblée, Retour scène ou écran de test (voir « Le cadre de sortie »). Pour l'Assemblée, son étiquette dit si la salle voit le programme (voir « Au programme ou en direct ? ») |
| **SUIVANT** | Le moniteur de ce que « Suivant » enverra |
| **Inspecteur** | Les propriétés de l'élément et de la diapositive choisis |

La Bibliothèque et l'Inspecteur se replient d'un clic (bouton ‹ ou › de leur en-tête) et laissent un rail à leur nom pour les rouvrir. Dans une fenêtre étroite, l'Inspecteur se replie de lui-même. Les boutons − et + de la zone Édition changent la taille des vignettes.

**Trois réalités à ne pas confondre.** Elles sont lues à un seul endroit du logiciel (l'« état d'antenne ») ; les étiquettes du déroulé et des vignettes, le moniteur, les puces en haut à droite, la barre d'état, le journal et la télécommande disent donc toujours la même chose.

- **Le programme** — la diapositive que vous avez envoyée (« Envoyer en direct », double-clic, « Suivant »).
- **SALLE** — ce que montre réellement la sortie de l'Assemblée : *en direct*, *noir*, *sécurité*, *rien au programme*, *ouverture…*, *sortie fermée* ou *écran déconnecté*. Un clic ouvre le réglage des écrans.
- **STREAMING** — l'état de la diffusion en ligne, **lu** auprès d'OBS quand il est relié (*en diffusion*, *à l'arrêt*, *non relié*, *OBS injoignable* ; un simulateur est signalé). Lyne Studio ne démarre ni n'arrête la diffusion, et cet état ne change rien à la projection.

L'avancement du **service** (en préparation, en cours, terminé) est un autre repère encore : « en cours » veut seulement dire qu'une diapositive a déjà été envoyée au programme.

### Au programme ou en direct ?

| Étiquette | Quand | Ce que voit la salle |
| --- | --- | --- |
| **EN DIRECT** (rouge plein) | Une diapositive est au programme **et** la sortie de l'Assemblée l'affiche réellement | La diapositive |
| **AU PROGRAMME** (contour gris) + *SORTIE FERMÉE*, *OUVERTURE DE LA SORTIE…* ou *ÉCRAN DÉCONNECTÉ* | Une diapositive est au programme, mais la sortie est fermée, pas encore confirmée, ou son écran est débranché | Rien |
| **EN ATTENTE** | Rien n'a encore été envoyé | Du noir si la sortie est ouverte, rien sinon |
| **RÉPÉTITION** (ambre) | Mode répétition | Ce qui était au programme : les sorties publiques ne bougent pas |

- « Réellement » veut dire que le moteur l'a confirmé : la fenêtre de sortie a présenté une première image sur l'écran demandé et, en plein écran, son placement a été contrôlé. Après « Ouvrir », l'étiquette passe donc par *ouverture…* avant de devenir rouge (une fraction de seconde en général, un peu plus de deux secondes en plein écran système).
- Fermer la sortie ou débrancher son écran fait tomber « EN DIRECT » aussitôt, affiche un avertissement, et **conserve** le programme et le service. Au retour de l'écran, l'étiquette ne redevient rouge qu'après une nouvelle confirmation.
- La barre d'état, en bas, le dit en une phrase : ce qui est à l'antenne (la base et les superpositions allumées) et où cela va, par exemple « ANTENNE : Caméra « Ogah » + Bandeau → Salle : projection sur « HP 527sf » » ou « ANTENNE : Diapo « Chant — Refrain » → Salle : sortie fermée — rien n'est projeté » ; puis « Retour scène : … » et « Streaming : … ». Le moniteur de gauche porte la même phrase en titre (sans la destination). Le journal écrit « En direct : … » ou « Au programme (sortie fermée) : … » selon le cas ; la barre d'état ne reprend que ses avertissements et erreurs, pour ne jamais contredire l'état présent.
- La télécommande Lyne Remote affiche la même étiquette, avec la raison quand la salle ne voit pas le programme.

### Le cadre de sortie

Le moniteur de gauche montre **l'image que la sortie vient réellement d'afficher**, relue sur sa fenêtre — pas un second rendu fait à côté. Ce qu'il montre est ce que voit la salle (ou la scène), noir, sécurité, vidéo et animations compris.

- **Choisir la sortie** : la liste sous le cadre (*Assemblée*, *Retour scène*, *Écran de test*). L'étiquette du cadre suit : l'état du programme pour l'Assemblée, *RETOUR SCÈNE* ou *ÉCRAN DE TEST* sinon.
- **IMAGE DE LA SORTIE** (coin haut gauche) : l'image réelle. La légende dit sur quel écran, et combien d'images par seconde la sortie rend (« image fixe » quand rien ne bouge).
- **Le signal** (coin bas droit, sur chaque moniteur) : **SIGNAL ACTIF 1080p30** (la sortie rend des images, avec sa définition et sa cadence), **IMAGE FIXE 1080p** (rien ne bouge : une diapositive, une image), **AUCUN SIGNAL** (sortie fermée ou écran perdu ; ou une caméra en base qui n'envoie plus d'image : la salle voit sa dernière image, figée — jamais dit « image fixe »), **NOIR**, **SÉCURITÉ**. Sur PREVIEW : SIGNAL ACTIF ou AUCUN SIGNAL pour une caméra, VIDÉO, IMAGE FIXE. Le survol en donne la raison.
- **APERÇU CALCULÉ · NON PROJETÉ** : la sortie de l'Assemblée est fermée, s'ouvre ou a perdu son écran. Il n'y a donc pas d'image réelle ; le cadre montre ce qui est au programme, calculé à la régie, pour que vous puissiez continuer à préparer. Rien de cela n'est projeté.
- Retour scène ou écran de test fermés : le cadre le dit (« Retour scène fermé : aucune image ») ; aucune image n'est inventée.
- L'image est relue environ 12 fois par seconde (moins pour une sortie plus grande que le 1080p) et réduite pour le cadre. La relecture ne tourne que quand le cadre est visible et regarde cette sortie. Sur ce poste, avec une vidéo en lecture, la sortie a rendu autant d'images avec et sans relecture.

**Un texte coupé se lit en entier au survol.** Titres longs, noms de médias, références bibliques : quand la place manque, le texte se termine par « … » et le survol l'affiche en entier. Les titres du déroulé, de la bibliothèque et des moniteurs prennent deux lignes avant d'être coupés. Dans une fenêtre basse, l'onglet Médias défile en entier pour que la liste reste visible.

**Une commande grisée dit pourquoi.** Survolez-la : la raison s'affiche en bas de la fenêtre. Cliquez dessus : la raison apparaît en bandeau. Les fonctions qui demandent un matériel que Lyne Studio ne pilote pas (le bouton « Audio · caméra » du groupe Matériel) l'indiquent de la même façon.

## Les trois repères du direct

| Repère | Couleur | Ce que c'est |
| --- | --- | --- |
| **EN DIRECT** | rouge | Ce que voit l'assemblée en ce moment — seulement si la sortie de l'Assemblée affiche réellement ; sinon l'étiquette est **AU PROGRAMME**, en gris |
| **SUIVANT** | orange | Ce que « Suivant » enverra au programme |
| **Sélection** | bleu | Ce que vous regardez ou modifiez ; ne touche jamais le programme tant que vous ne l'envoyez pas |

Vous pouvez donc préparer, corriger ou réordonner le déroulé pendant le direct sans rien changer à l'écran de l'assemblée.

## Préparer un service

1. **Nouveau service…** (barre supérieure ou menu Fichier). Chaque modification est enregistrée aussitôt sur le poste : il n'y a pas de bouton « Enregistrer ».
2. Dans la **Bibliothèque** (panneau de gauche), ajoutez au déroulé :
   - **Chants** — créez ou collez un chant ([format texte](formats/chant-texte.md)), puis « Ajouter au déroulé » ;
   - **Bible** — importez une traduction que votre organisation a le droit d'utiliser ([format](formats/bible-json.md)) ; la recherche et l'envoi se font dans l'[espace Bible](#lespace-bible) ;
   - **Médias** — importez image, vidéo ou son ; chaque fichier est **testé par décodage** avant d'être proposé ; un format non pris en charge est refusé avec son motif, et une conversion hors direct est proposée si `ffmpeg` est installé (l'original est conservé). « Utiliser en fond de diapositive » place le média choisi derrière le texte de la diapositive sélectionnée ;
   - **Annonces** — annonce, compte à rebours ;
   - **Section** et **Libre** dans le déroulé, pour structurer et pour des diapositives à la main.
3. Glissez un élément de la bibliothèque dans le déroulé pour le placer, ou utilisez les flèches ▲ ▼. Dupliquer, masquer (« Suivant » saute l'élément), supprimer (avec confirmation, et annulable).
4. **Inspecteur** (panneau de droite) : titre, thème, notes de régie de l'élément ; repère, notes de scène et fond de la diapositive (thème, couleur, dégradé, image ou vidéo) ; objets texte, forme et image (taille, couleur, alignement, position par valeurs — ou à la souris, dans la scène : voir « Composer une diapositive »). « Revenir au thème » retire les réglages propres à un objet.
5. **Thèmes** : onze thèmes intégrés — Nuit, Clair, Bandeau, Annonce, Compte à rebours, et les thèmes modernes Aurore, Océan, Ardoise, Papier, Sous-titres (paroles en bas de l'image, par-dessus une vidéo) et Contraste fort (très lisible) ; dupliquez-en un pour créer le vôtre. Changer le thème du service rhabille toutes les diapositives.

Annuler / Rétablir (menu Édition, raccourcis habituels) couvrent les cent dernières modifications du service.

## Retrouver et réutiliser : l'onglet Contenus

L'onglet **Contenus** de la bibliothèque rassemble tout ce qui peut repasser au programme : chants, médias, **éléments gardés** (annonces, titres, sous-titres, bandeaux, passages…) et modèles de titres.

- **Chercher** : un seul champ, pour le titre, l'auteur, les paroles, le texte des diapositives, les mots-clés, la langue et la catégorie — sans tenir compte des accents ni des majuscules.
- **Filtrer** : par type (Chants, Médias, Gardés, Modèles — chacun dit combien il en contient), par **★ Favoris**, ou par mot-clé (un clic sur `#mot` ; un second le retire).
- **Marquer** : l'étoile d'une ligne en fait un favori ; ses mots-clés, sa langue et sa catégorie se saisissent sous la liste. Les favoris viennent en tête.
- **Réutiliser** : « + » ou double-clic ajoute le contenu au déroulé, après l'élément sélectionné. Un modèle de titre s'ouvre d'abord dans l'onglet Titres pour recevoir ses textes.
- **Garder** : dans le déroulé, « Garder » range une copie de l'élément sélectionné dans la bibliothèque. Ajouté ensuite à un autre service, c'est une copie indépendante : la retoucher ne change pas l'original gardé. Les chants et les médias, déjà dans la bibliothèque, ne se « gardent » pas : on les marque.

Chaque ligne affiche **les droits déclarés** à l'entrée du contenu dans la bibliothèque ; « non renseigné » y est signalé. Les repères et les éléments gardés restent sur le poste : ils ne sont pas synchronisés avec Lyne Admin.

## L'espace Bible

Bouton **Bible** dans l'en-tête de la zone Édition, raccourci Ctrl+B, ou **Ouvrir** dans l'onglet Bible de la bibliothèque. L'espace prend la place de la zone Édition : le déroulé, les moniteurs et la barre de commande restent en place, et le direct continue pendant qu'on cherche.

**Un seul champ.**

- Une **référence** est lue aussitôt, en français ou en anglais, abrégée ou non : `Jean 3:16-18`, `jn 3 16`, `Jn 3,16-18`, `John 3:16-4:2` (à cheval sur deux chapitres), `Ps 23-24`, `1 Co 13:4-7, 13`, `Rm 8:28 ; 12:1-2`. Une abréviation qui peut désigner deux livres (« Phi », « Jud ») est refusée avec les deux noms.
- Un **nom de livre** seul l'ouvre pour choisir un chapitre.
- Tout autre texte est **cherché par mots** dans la traduction choisie (ou dans toutes, case « Mots : toutes les traductions ») : sans tenir compte des accents ni des majuscules, chaque mot devant commencer un mot du verset ; une expression entre guillemets se cherche telle quelle. La recherche se fait sur le poste, sans Internet, hors du fil de l'affichage.

**Lire.** Le passage s'affiche avec deux versets de contexte avant et après, et, à droite, **les diapositives telles qu'elles passeront au programme**. « Précédent » et « Suivant » passent aux versets d'avant ou d'après, en même nombre, d'un chapitre à l'autre ; « − verset » et « + verset » raccourcissent ou allongent ; « Chapitre ◀ ▶ » change de chapitre.

**Parcourir.** Livre → chapitre → verset ; seuls les livres et chapitres présents dans la traduction sont proposés.

**Comparer.** Avec au moins deux traductions installées, « Comparer » affiche le même passage côte à côte.

**Mise en page.** Numéros de versets, référence en légende, sigle de la traduction, un verset par ligne, nombre de versets par diapositive au plus, et **thème du passage** (celui du service par défaut). Chaque diapositive est remplie **à la taille du texte du thème, sans jamais la réduire** : Lyne mesure le texte comme la sortie le dessinera. Un verset trop long pour une diapositive est découpé en morceaux de longueurs voisines, de préférence en fin de phrase, numérotés « (1/2) », « (2/2) ». Sous les diapositives, l'espace Bible dit la taille réelle du texte sur l'écran de l'Assemblée (« Texte à 52 px sur l'écran de l'Assemblée « Projecteur » (1280 × 720). Aucune diapositive réduite. »).

**Droits.** La traduction lue affiche ses droits, sa source et ses conditions d'usage telles que déclarées dans le fichier importé ; « non renseigné » est signalé.

**Envoyer.**

| Geste | Effet |
| --- | --- |
| **Ajouter au déroulé** (Entrée) | Place le passage après l'élément sélectionné et le montre dans l'aperçu ; rien ne part au programme |
| **Envoyer en direct** (Maj+Entrée) | Place le passage juste après ce qui est au programme et l'y envoie, en un geste |
| **Clic sur un verset** (« Clic = direct » allumé) | La diapositive qui porte ce verset passe au programme. Au premier clic, le passage affiché va au déroulé juste après ce qui est au programme ; les clics suivants se déplacent dans ce même élément, en avant comme en arrière, sans en ajouter. Un verset du contexte (au-dessus ou au-dessous du passage) ouvre son chapitre |
| **☆ Favori** | Garde la référence dans les favoris |

**Lire en suivant.** Ouvrez le chapitre (« Romains 5 »), puis cliquez chaque verset au moment où il est lu : il part au programme, et la lecture le surligne de la couleur du programme (rouge en direct, gris si la sortie est fermée). → et ← continuent d'avancer diapositive par diapositive. Pour un seul verset par diapositive, réglez « Mise en page › versets par diapositive » sur 1 ; sinon, le clic envoie la diapositive qui contient le verset. **Clic = direct** éteint, un clic ouvre le verset seul, sans rien envoyer : pour préparer.

L'**historique** garde les trente derniers passages ajoutés ou envoyés. Favoris, historique et réglages sont gardés sur le poste.

**Un passage du déroulé garde sa traduction, sa référence, sa mise en page et son thème** : changer ensuite les réglages de l'espace Bible ne le touche pas. Sélectionné, il montre dans l'inspecteur sa référence, sa traduction, sa source, ses conditions d'usage, et dit si chaque diapositive tient dans son thème.

- **Reprendre…** rouvre le passage dans l'espace Bible avec tout cela ; on change la référence, la traduction ou la mise en page (pour lui seul), puis **Mettre à jour l'élément** le remplace à sa place, en une étape à annuler. Un titre changé à la main est gardé. **Abandonner** laisse l'élément tel qu'il était.
- Changer le **thème** d'un passage dans l'inspecteur le redécoupe pour la taille de texte du nouveau thème, dans la même étape. **Remettre en page** fait de même après une modification du thème lui-même.
- Un passage dont on a retouché les diapositives à la main n'est jamais redécoupé en silence : l'inspecteur dit s'il déborde, et invite à le reprendre.

Lyne ne fournit aucun texte biblique. L'onglet Bible de la bibliothèque liste les traductions installées avec **les droits, la source et les conditions d'usage déclarés à l'import** ; « non renseigné » y est signalé.

La rapidité de la recherche est mesurée sur un corpus de référence publié : voir [les mesures](performance/bible-recherche.md).

## Composer une diapositive : la scène et les fonds

**La scène.** Dans la zone Édition, sélectionnez une diapositive puis **Scène** : elle s'affiche en grand, et chaque objet (texte, forme, image, vidéo) se saisit à la souris.

- **Glisser** un objet le déplace ; **glisser sa poignée** (coin bas-droit) le redimensionne. La retouche est enregistrée au relâchement.
- **Suppr** (ou ⌫) retire l'objet choisi, **⌘D** le duplique (la copie, légèrement décalée, se place juste devant). Les flèches restent à « Suivant » et « Précédent ».
- L'objet saisi est celui que détaille l'inspecteur : texte, police, taille, couleur, alignement, opacité, cadrage (image et vidéo), boucle (vidéo), mouvement, lisibilité, l'ordre des calques (▲ ▼), « Dupliquer » et « Supprimer ».
- « + Texte » et « + Forme » ajoutent un objet ; une **image** ou une **vidéo** se pose depuis l'onglet Médias (« Poser sur la diapositive »).
- **Une vidéo par diapositive** : le direct n'a qu'un lecteur. Une diapositive qui a déjà un fond vidéo ou son, ou une vidéo posée, refuse la seconde et dit pourquoi. Dans la régie, une vidéo posée se montre par son image fixe et sa durée ; elle ne joue qu'à l'antenne.
- « Zones » affiche les zones de sécurité ; « Vignettes » revient à la vue d'ensemble.
- Tout se rattrape avec **Annuler** (cent dernières modifications), et dupliquer une diapositive garde ses objets.

**Mettre en forme un texte.** Choisissez l'objet texte dans l'inspecteur (liste « Objets ») :

- La zone de texte montre la mise en forme telle qu'elle sera projetée. **Sélectionnez une partie** du texte à la souris, puis **G** (gras), **I** (italique), **S** (souligné) ou **Couleur** : seule la sélection change. **Sans sélection**, le style va à tout le bloc. La ligne à côté des boutons dit où il s'applique (« Sur la sélection (10 caractère(s)) » ou « Sur tout le texte ») ; un bouton allumé signale un style présent partout, « ≈ » un style présent sur une partie seulement.
- **Police** (liste des polices du poste, ou celle du thème), **Graisse**, **alignement** (gauche, centre, droite, justifié), **Capitales**.
- Chaque valeur chiffrée — taille, interligne, espacement des lettres, opacité, position et taille, durées du mouvement, contour, aplat, cadrage, opacité et assombrissement du fond — se règle **à la souris** : − et + avancent d'un pas, le curseur va plus vite. La valeur s'affiche avec son unité (px, %, ×, s) ; on peut aussi la taper (virgule ou point), sans obligation. Au minimum ou au maximum, le bouton concerné se grise et dit pourquoi.
- **Couleurs.** Le bouton de couleur ouvre un sélecteur : couleurs de base, couleurs du thème, couleurs récentes, réglage rouge / vert / bleu et **transparence**, code HEX (`#RRGGBB`, ou `#AARRGGBB` avec transparence), et « Couleur du thème » pour revenir à celle du thème. Le damier sous l'échantillon montre la transparence.
- « Style du thème » retire d'un coup la mise en forme propre à l'objet.

Chaque réglage s'enregistre aussitôt et redessine la vignette, la scène et l'aperçu ; **rien ne part à l'antenne** sans « Envoyer en direct » ou « Appliquer au direct ».

**Retoucher la diapositive au programme.** Une retouche — dans la scène, l'inspecteur ou les fonds — reste **hors antenne** : la sortie garde la version envoyée.

- Dès que vous regardez la diapositive au programme, une bande le rappelle dans la zone Édition. Après une retouche, le cadre de sortie porte *RETOUCHES EN ATTENTE*.
- **Appliquer au direct** (bande de la zone Édition, ou menu Présentation) envoie les retouches sans relancer la diapositive : un compte à rebours continue, une vidéo ne repart pas du début si son média n'a pas changé.
- Un nouvel **Envoyer en direct** de la même diapositive les applique aussi, en la relançant.
- Annuler la retouche fait disparaître l'attente.

Les retouches des autres diapositives ne touchent jamais l'antenne, et la lecture d'une vidéo continue pendant qu'on édite autre chose.

**Après une panne.** Chaque modification est écrite sur le poste au moment où elle est faite. Si Lyne Studio s'arrête brutalement (plantage, coupure), le service se rouvre au redémarrage avec ses dernières modifications, et la reprise du direct est proposée sans rien envoyer à l'écran.

**Les fonds.** Dans l'inspecteur, « Fond de la diapositive » :

| Fond | Réglages |
| --- | --- |
| **Thème** | Le fond du thème du service ou de l'élément |
| **Couleur** | Une couleur unie |
| **Dégradé** | Deux couleurs, de haut en bas ou de gauche à droite |
| **Média** | Une image ou une vidéo de la bibliothèque (onglet Médias, « Utiliser en fond de diapositive ») : cadrage (remplir l'écran ou montrer en entier, partie montrée, zoom), point d'entrée et fin d'une vidéo, opacité, lecture en boucle |
| **Assombrir** | Pour tout fond propre à la diapositive : un voile noir qui garde le texte lisible |

**Thèmes personnels.** Dans l'onglet Thèmes, choisissez un thème puis **Dupliquer** : la copie se règle aussitôt (les thèmes fournis ne se modifient pas). Pendant le réglage, un aperçu du thème est redessiné à chaque changement, et la grille se réduit à une rangée pour laisser la place aux réglages.

- **Réglages rapides** : nom ; couleurs du haut et du bas du dégradé, du titre et du texte (sélecteur de couleurs) ; tailles du titre et du texte (− / +, curseur, valeur en px).
- **Image de fond** : une image de la bibliothèque (importée, ou prise dans Médias › « Fonds Lyne… »), posée **sur** le dégradé du thème. **Remplir** couvre tout l'écran (quitte à rogner l'image), **Ajuster** montre l'image entière avec le dégradé autour, **Étirer** l'adapte aux proportions de l'écran ; l'**opacité** laisse voir le dégradé au travers. « Aucune image » la retire. Une diapositive qui a son propre fond garde le sien ; une image introuvable laisse le dégradé seul au public et c'est dit à la régie.
- **Cadres** : bandeaux, encadrés, bandes de couleur. « + Cadre » pose un bandeau en bas de l'écran ; le cadre choisi se règle à la souris — position et taille (en % de l'écran), couleur, opacité, coins arrondis, bordure (couleur, épaisseur), **au-dessus du texte** (logo, encadré posé sur le texte) ou dessous, et **sur toutes les diapositives** ou seulement sur les chants, les versets, les annonces… La liste suit l'ordre d'empilement : ▲ monte un cadre au-dessus du suivant, ▼ le descend (jamais sous l'image de fond), ✕ le retire. Douze cadres au plus par thème.
- Le thème peut aussi porter des zones de texte et des zones libres (voir le [format des thèmes](formats/diapositive.md#mise-en-page-propre-au-thème-facultative)) ; leur réglage à la souris, directement dans l'aperçu, viendra ensuite.

Les médias utilisés — par les diapositives comme par le thème (image de fond comprise) — voyagent dans le paquet `.lyne-show` du service.

## Médias : bibliothèque, listes de lecture, lecture

**L'onglet Médias** est un panneau de régie :

- **Fonds Lyne…** ouvre une galerie de quatorze fonds dessinés par Lyne — dégradés (Aurore, Océan profond, Forêt, Ardoise, Braise), lumières (Minuit, Lumières dorées, Rayons), motifs (Lignes, Facettes, Vagues, Cercles) et fonds clairs (Papier, Brume pastel). Un clic ajoute le fond à la bibliothèque en 1920 × 1080, avec les droits « Contenu de l'organisation » ; il se pose ensuite comme tout média (fond de diapositive, déroulé, liste). Un fond déjà ajouté est marqué et n'est pas ajouté deux fois. Ces fonds sont produits par l'application, sans téléchargement ni image d'autrui.

- chaque ligne montre une **vignette** (la vraie image d'une vidéo, l'image elle-même ; ♪ pour un son), la durée, les dimensions, le codec et le dossier ;
- la **fiche** du média choisi donne le type, la durée, les dimensions, les codecs vidéo et son, la taille, le chemin du fichier, son **état** (présent ou introuvable ; copie gardée par Lyne ou lien vers le fichier d'origine), les droits et le **dossier**. Tapez un nom de dossier pour ranger le média ; un filtre « Dossier » apparaît alors au-dessus de la liste ;
- **Aperçu** lit le média dans la fiche, marqué *APERÇU · HORS ANTENNE* : c'est le même moteur de lecture que le direct, mais un lecteur à part, jamais branché sur une sortie. Il est **muet** : « Son » ne s'active qu'en dehors d'un culte, car le son sort sur la même sortie audio que le direct ;
- **Relier le fichier…** retrouve un fichier déplacé ; un média introuvable est signalé en rouge dans la liste, la fiche et le déroulé.

**Formats non pris en charge.** Un fichier n'est ajouté qu'après un test de décodage réussi sur ce poste. Un fichier illisible (par exemple une vidéo VP9 en WebM) est refusé avec le motif — conteneur ou codec non pris en charge, ou fichier endommagé — et Lyne propose **Convertir en MP4 et importer la copie** : la conversion se fait hors direct avec `ffmpeg` s'il est installé, l'original n'est jamais modifié. Sans `ffmpeg`, le bouton est grisé et le dit.

**Listes de lecture** (onglet Listes) : créez une liste, ajoutez-y des médias depuis la fiche (« Ajouter à la liste »), réordonnez-les (▲ ▼), retirez-en (✕). **Ajouter au déroulé, enchaînée** place une section au nom de la liste, puis un élément par média : chacun passe au suivant à sa fin, le dernier finit au noir. Une seule étape à annuler. Supprimer une liste demande confirmation et ne touche à aucun média.

**Mise à l'échelle et cadrage** (inspecteur, fond média ou image/vidéo posée) :

| Mode | Effet |
| --- | --- |
| **Ajuster** | Le média entier, avec des bandes si ses proportions diffèrent |
| **Remplir** | Remplit le cadre, quitte à rogner |
| **Étirer** | Déformé pour remplir exactement |
| **Remplir avec flou** | Le média entier, posé sur un fond fait de lui-même, agrandi et flouté |

Le **cadrage** choisit la partie gardée quand le média dépasse (horizontale, verticale, en %) et l'**agrandissement** (100 à 400 %) ; « Recentrer » revient au centre. Ces réglages sont enregistrés dans le service et voyagent dans son paquet `.lyne-show`. L'éditeur, les moniteurs et les sorties utilisent le même rendu : ce qui est réglé est ce qui est projeté.

**Lecture au programme** (barre de commande, groupe « Média au programme ») : **Lecture / Pause / Reprendre**, **Arrêt** (revient au point d'entrée), **Boucle** (pour ce passage), **timeline** pour se déplacer, volume, temps écoulé et durée. Dans l'inspecteur, pour une vidéo ou un son :

- **Début (s)** : le point d'entrée — le média démarre là, et « Arrêt » y revient ;
- **À la fin** : *noir* (par défaut pour un élément média : pas d'image figée), *garder la dernière image* (par défaut pour un fond), ou *passer au suivant* (enchaîne l'élément suivant du déroulé). La barre de commande rappelle ce qui est prévu (« fin : noir ») ; un clip terminé se relit avec « Lecture ».

## Séquences de montage (timeline)

Une **séquence** superpose, sur une même règle de temps, des vidéos, des images, des textes, des titres et des sons. Dans le déroulé, **+ Séquence** : l'élément « Séquence » s'ouvre dans la zone Édition, sur sa timeline. Le déroulé reste le conducteur : une séquence se joue quand vous l'envoyez, et ne fait passer à l'élément suivant que si vous l'avez demandé.

**La timeline.** Les pistes s'empilent : celle du haut de la liste passe **par-dessus** les autres (Son, Titres, Textes, Images, Vidéo par défaut). La règle indique le temps ; un clic dessus (ou dans une piste) place le **curseur** rouge, que suit l'aperçu. Les **repères** (▼) se posent au curseur ; un clic y ramène, un double-clic les retire.

**Les gestes.**

| Geste | Effet |
| --- | --- |
| **+ Média**, **+ Texte**, **Textes…** | Pose une image, une vidéo, un son de la bibliothèque, ou un texte, au curseur, sur la piste choisie (sinon la première qui convient). « Textes… » reprend à la suite les diapositives d'un chant, d'un passage ou d'une annonce du déroulé, comme des sous-titres |
| Glisser un clip | Le déplace, vers une autre piste du même genre au besoin ; il s'aimante aux bords des autres clips, aux repères et au curseur (« Réglages › Aimanter »). Une place prise est refusée, avec ce qui l'occupe |
| Glisser un bord | Raccourcit ou prolonge ; par le début, le point d'entrée dans le média suit ; une vidéo sans boucle ne dépasse pas la fin de son fichier |
| **✂** | Coupe le clip choisi au curseur ; les images clés et le point d'entrée restent continus |
| **Dupliquer**, **Retirer** | Copie juste après, ou retire (⌘Z le rétablit) |
| **−**, **+** | Zoom de la règle |
| **+ Piste** | Vidéo, Images, Textes, Titres ou Son. Une piste « Caméra » est grisée : aucune caméra n'est pilotée par Lyne |

En tête de chaque piste : **V** (visible), **M** (muette, pour la vidéo et le son), **S** (solo : seules les pistes en solo se voient et s'entendent), **🔒** (verrouillée : plus aucun clip ne bouge), et **⋯** (passer par-dessus ou dessous, supprimer).

**Régler un clip.** Choisi dans la timeline, il se règle dans l'**inspecteur**, à la souris : opacité, échelle, position, volume, fondus d'entrée et de sortie, taille du texte — chaque valeur avec son unité, et ses boutons − et + ; le texte se tape dans son champ. Le bouton **◇** pose une **image clé** à l'instant du curseur : la propriété s'anime alors d'une image clé à l'autre, et la régler pose ou corrige l'image clé du curseur (**◆**, pour la retirer). Cadrage (Ajuster, Remplir, Étirer), **recadrage** (de 100 à 400 % : la partie gardée grossit dans le cadre, et « Partie ↔ / ↕ » choisit laquelle) et boucle du média complètent. Les clips d'image et de vidéo montrent une vignette, ceux de son leur **forme d'onde** quand le décodeur sait lire le fichier.

**Aperçu et antenne.** L'**aperçu** de la zone Édition a son propre lecteur : ▶ et ■ le jouent sans rien diffuser (sans son, sauf « Réglages › Son de l'aperçu »). **Envoyer en direct** envoie la séquence au programme, qui la joue depuis le début ; la barre de commande devient « Séquence au programme » : lecture, pause, arrêt, déplacement, boucle. Une retouche faite pendant la lecture reste **hors antenne** jusqu'à « Appliquer au direct », qui garde l'instant. Noir et Sécurité passent par-dessus sans arrêter la lecture ; « Effacer › Média » masque les images et coupe le son, « Effacer › Texte » masque textes et titres.

**Fin** (« Réglages ») : garder la dernière image (par défaut), noir, ou passer à l'élément suivant ; « Boucle » fait recommencer la séquence. Un média disparu est signalé dans la timeline et en régie, la séquence continue sans lui.

Limites : pas de transition fondue entre deux clips d'une même piste (posez-les sur deux pistes et faites un fondu sur celle du dessus) ; chaque clip vidéo ou son a son propre décodage, plusieurs vidéos à la fois en demandent autant ; un clip en boucle recommence au début de son fichier, pas à son point d'entrée.

## Importer une présentation PowerPoint

Dans le déroulé, **+ Présentation…** puis choisissez un fichier **.pptx**. Lyne l'**analyse d'abord** et affiche un rapport : pour chaque diapositive, ce qui sera **repris**, **converti** (adapté sans changer l'apparence : puces, groupes…), **à vérifier** (repris, mais l'apparence change : rotation, mise en forme mixte, police absente…) ou **ignoré** (tableau, graphique, forme sans équivalent, animations…). Rien n'est importé avant ce rapport, et le fichier d'origine n'est jamais modifié.

- **Importer modifiable** : un élément « Présentation » au déroulé, une diapositive Lyne par diapositive, avec ses textes, images, formes, vidéo, fond, transition en fondu et notes (notes de scène). Tout se retouche dans l'éditeur ; les images et la vidéo rejoignent la bibliothèque, avec la provenance et les droits choisis dans la boîte. Une vidéo n'est reprise qu'après un test de décodage réussi.
- **Importer aplatie** : une image par diapositive, dessinée par LibreOffice — l'apparence est gardée, le texte n'est plus modifiable. Il faut **LibreOffice** sur le poste ; sans lui, le bouton est grisé et le dit.
- Une copie du fichier d'origine est gardée dans la bibliothèque du poste. L'import s'annule en une étape.

Le détail de ce qui est repris, et de ce qui a été vérifié, est dans [la matrice de compatibilité](formats/import-pptx.md).

## Titres et sous-titres animés

Onglet **Titres** de la bibliothèque (aussi dans Contenus › Modèles). Seize modèles de Lyne : *Paroles — ligne à ligne*, *Sous-titre*, *Bandeau — nom et fonction*, *Annonce — titre et détail*, *Verset — mot à mot*, *Compte à rebours*, *Bumper — titre plein écran*, *Ouverture de prédication*, et les modèles modernes *Citation*, *Bienvenue*, *Événement — date et lieu*, *Points clés* (un point par ligne, qui apparaissent l'un après l'autre), *Bandeau moderne — pastille*, *Temps de prière*, *Offrandes*, *Fin du culte — à bientôt*.

1. Choisissez un modèle et saisissez ses textes. Tant qu'un champ est vide, l'aperçu montre un texte d'exemple ; **seul ce que vous saisissez va au déroulé**.
2. L'**aperçu** joue l'animation avec le thème du service ; « ▶ Rejouer l'animation » la rejoue avant diffusion.
3. « Ajouter au déroulé », puis envoyez-le au programme comme n'importe quel élément. Le moniteur du programme joue ce que joue la sortie.

**Retoucher** — dans l'inspecteur, pour chaque objet du titre (texte ou forme) :

| Réglage | Effet |
| --- | --- |
| Texte, taille, graisse, couleur, alignement, position | Comme pour toute diapositive |
| Mouvement : entrée, sortie | Fondu, montée, glissement, zoom, apparition masquée, mot à mot, ligne à ligne |
| Durée, délai, tenue | En secondes. Tenue 0 : l'objet reste ; sinon il repart de lui-même (un bandeau qui s'efface après 8 secondes, par exemple) |
| Contour, fond sombre | Pour garder un texte lisible sur une image ou une vidéo |
| Capitales | Passe le texte en capitales |

Pour la diapositive : **Arrivée de la diapositive** — franche, ou en fondu enchaîné avec sa durée. Le fond se change comme ailleurs (thème, couleur, ou un média de la bibliothèque, vidéo en boucle comprise).

**Zones de sécurité** — bouton « Zones » : deux cadres sur les aperçus. Hors du cadre turquoise (93 %), un écran ou un vidéoprojecteur peut rogner l'image ; dans le cadre ambre (90 %), un titre reste lisible partout. Ils n'apparaissent jamais à l'antenne.

**Secours statique** — une animation ne vaut jamais une sortie qui saccade. Pendant qu'un titre s'anime, Lyne mesure le temps que prend chaque image de la sortie ; si elle peine durablement (moins de 20 images par seconde), les animations sont suspendues, les titres s'affichent d'un coup, immobiles, et un bandeau vous le dit. Le bouton **Animations** de la barre de commande indique l'état (*Animations*, *Immobiles*, *Secours statique*) ; un clic coupe les animations pour tout le service, ou les réessaie après un secours.

Ces modèles sont des compositions de Lyne : ils n'embarquent ni police ni image tierce. Ce ne sont pas des séquences vidéo : pour un générique monté ailleurs, importez la vidéo dans les médias.

## Régler les écrans

Bouton **Écrans** (ou menu Affichage › Configuration des écrans et retour scène…).

- Chaque écran détecté reçoit un rôle : **Aucune**, **Assemblée** ou **Retour scène**. L'écran qui porte la fenêtre de régie est signalé.
- **Identifier** affiche un numéro sur chaque écran pendant 3 secondes ; **Tester** affiche une mire sur l'écran choisi pendant 5 secondes.
- **Appliquer** ouvre les sorties ; **Annuler** abandonne les changements non appliqués ; **Restaurer la configuration précédente** reprend celle qui était en service avant la dernière application.
- Sur un écran externe, la sortie s'ouvre en **plein écran sans bordure**. Sur l'écran de la régie, elle s'ouvre en fenêtre pour ne pas recouvrir le poste de travail. Si une sortie ne se place pas sur l'écran demandé, Lyne la referme et l'indique plutôt que d'afficher au mauvais endroit.
- La configuration est retenue : au lancement suivant, les sorties se rouvrent sur les mêmes écrans s'ils sont présents.
- **Écran débranché** : un bandeau vous avertit, le direct et le déroulé sont conservés, et la sortie reprend dès que l'écran revient.

### Retour scène

Dans la même fenêtre : ce que voit l'orateur — diapositive en cours, suivante, notes, horloge, minuterie — ou un **miroir** de l'assemblée. Un **message privé** peut lui être affiché sans toucher à l'écran de l'assemblée. Pendant une vidéo, un son ou une séquence au programme, le retour scène montre aussi son état et **le temps qui reste** (« −0:12 »), pour finir avec l'image.

## Conduire le direct

| Commande | Raccourci d'origine | Effet |
| --- | --- | --- |
| Suivant | → ou Page suivante | Diapositive suivante au programme |
| Précédent | ← ou Page précédente | Diapositive précédente |
| Envoyer en direct | Ctrl+Entrée | Envoie la sélection au programme : elle est en direct si la sortie de l'Assemblée affiche (double-clic sur une diapositive : idem) |
| Noir | F12 | Écran noir immédiat ; rappuyer restaure exactement l'image |
| Sécurité | F9 | Diapositive de sécurité aux couleurs du thème ; idem |
| Effacer texte | Ctrl+T | Retire le texte, garde le fond |
| Effacer média | Ctrl+Maj+M | Retire le média et arrête sa lecture |
| Annonces › Lancer, puis Suivante | Ctrl+Maj+A | Fait passer les annonces du déroulé en boucle **par-dessus** le programme, sans le changer ; un nouvel appui passe à la suivante |
| Effacer annonces | Ctrl+Alt+A | Retire le calque des annonces : le programme revient tel qu'il était |
| Effacer tout | Ctrl+Maj+Retour arrière | Vide la sortie (texte, média, annonces) ; le déroulé et la position ne changent pas |
| Lecture / pause du média | Ctrl+Espace | Sur le média au programme |
| Mode répétition | Ctrl+R | Les diapositives défilent en régie **sans atteindre la sortie publique** |

Sur macOS, Ctrl correspond à ⌘. Tous les raccourcis se modifient dans **Aide › Raccourcis clavier…** ; un doublon est refusé avec le nom de l'action qui l'utilise déjà.

**Le clavier revient à la régie.** Un champ de saisie (recherche, titre, notes…) garde le clavier tant qu'on clique dans sa zone. Un clic dans une autre zone — le déroulé, les moniteurs, la barre de commande — rend le clavier à la régie : → passe alors à la diapositive suivante au lieu de déplacer le curseur du champ.

**Les calques du programme**, de bas en haut : le média de fond, le texte de la diapositive, les annonces, puis la diapositive de sécurité et le noir. Chacun s'efface sans toucher aux autres ni au déroulé ; « Effacer tout » retire texte, média et annonces et lève Noir et Sécurité.

**Annonces.** « Annonces › Lancer » fait passer les éléments « annonce » visibles du déroulé, l'un après l'autre et en boucle, par-dessus ce qui est au programme. Chacun reste la durée de son élément (de 3 à 120 secondes), sinon 8 secondes. Le pointeur ne bouge pas : « Suivant » continue d'avancer dans le déroulé dessous. Le moniteur du programme affiche « ANNONCES ». Une annonce retouchée est montrée retouchée ; masquée ou retirée, la boucle passe à la suivante, et s'il n'en reste plus le calque s'efface de lui-même. Le fond vidéo d'une annonce y reste immobile.

Une vidéo ou un son démarre à l'envoi au programme. **Où en est la lecture** se lit sans ouvrir de panneau : sur la ligne du déroulé au programme (« ▶ −0:12 · En lecture », « ❚❚ −0:12 · En pause », « ▶ En boucle », « ■ Terminé » : le temps qui reste vient en premier), dans la barre de commande (position, durée, ce qui se passe à la fin) et au retour scène. Cela vaut pour une vidéo, un son, un fond vidéo et une séquence.

**Fond épinglé (composition en direct).** Dans l'onglet Médias, la fiche d'une vidéo ou d'une image propose **Épingler en fond du direct** : le média reste en fond du programme quand les diapositives changent, et **continue de jouer** ; seules les diapositives (leur texte, leurs cadres) changent par-dessus, en fondu entre elles. C'est le geste pour lire la Bible ou les paroles **en bandeau par-dessus une vidéo** sans la couper : donnez au passage un thème à bandeau (« Sous-titres », ou un thème personnel dont le texte est placé en bas), épinglez la vidéo, puis lisez avec « Clic = direct » ou → / ←. La barre de commande montre **Fond épinglé ✕** tant qu'un fond est épinglé : un clic le détache et chaque diapositive retrouve son propre fond. « Média » (Effacer) masque et arrête le fond épinglé, sans le détacher : le verset suivant ne le fait pas revenir, « Média » le rend. Pendant qu'un fond est épinglé, la vidéo ou le son propre à une diapositive n'est pas lu (le lecteur du direct est occupé) : c'est signalé. Le fond épinglé revient avec une reprise après arrêt.

**Espace Régie (deux pistes).** À côté d'Édition et Bible, « Régie » place les moniteurs en haut : à gauche ce qui est au programme (l'image réelle de la sortie quand elle est ouverte), à droite **PREVIEW**, ce que « Prendre » ou « Suivant » enverra — la base préparée avec son bandeau et sa bande défilante. Dessous :
- **Prendre ▶** envoie PREVIEW à l'antenne avec la **transition** choisie : celle de la diapositive, **Cut** ou **Fondu** (une demi-seconde) ; **Vider PREVIEW** oublie la préparation (PREVIEW revient à la diapositive suivante).
- **Piste 2 — superpositions** : Bandeau, Bande défilante, Annonces, chacune avec **Aperçu** (prépare dans PREVIEW, l'antenne ne bouge pas) et **Direct** (à l'antenne tout de suite, PREVIEW ne bouge pas), et son état (à l'antenne, en PREVIEW, éteint). Elles passent toujours au-dessus des médias.
- **Incrustation (PiP)** : sa liste **Média…** propose les images, vidéos et caméras (le nom choisi s'écrit en entier sur la carte) ; un choix la prépare dans PREVIEW (ou l'envoie, avec « Clic = direct »). **Cadre…** la place dans un coin (↖ ↗ ↙ ↘) et règle sa taille (petit, moyen, grand). Elle passe au-dessus du fond de la base et **sous tout texte** : les paroles, un verset, un bandeau, un titre restent lisibles par-dessus. Une vidéo incrustée joue en boucle, avec son propre lecteur, en même temps que la vidéo de la base. **Son** : coupé par défaut (deux sons à la fois, risque de larsen) ; le bouton **Son** de la carte l'active, le volume se règle dans **Cadre…** (distinct de celui de la base). Le son part avec l'incrustation **quand elle est à l'antenne** : jamais depuis PREVIEW, pas en répétition, et pas deux fois si la même vidéo joue déjà en base. La carte dit où il en est : « Son coupé », « Son activé : s'entendra à l'antenne », « SON À L'ANTENNE · 80 % », « Son retenu » (la raison au survol), « Vidéo sans piste son ». Une image ou une caméra incrustées n'ont pas de son. L'état de la sortie Salle (fermée ou ouverte) ne change rien au son, comme pour la base : il sort par la sortie audio du Mac. « Audio · caméra » (Matériel non piloté) n'a rien à voir : Lyne ne pilote aucune console audio. « Effacer média » ne la retire pas ; « Effacer tout » oui ; elle revient avec une reprise après arrêt.
- **Piste 1 — base** : d'abord les sources (caméras du poste, téléphones), puis les éléments du déroulé en carrousel (**◀** et **▶** le font défiler, comme la molette), chacun avec Aperçu et Direct, puis les diapositives de l'élément choisi. Un clic sur une vignette la prépare dans PREVIEW ; avec **Clic = direct**, elle part à l'antenne ; un double-clic l'envoie toujours. **Diapositive choisie en bandeau** prépare (ou envoie) la diapositive choisie en bandeau.
Les cartes des deux pistes se rangent en grille : autant de colonnes que la largeur en permet (une carte fait au moins 170 px), si bien qu'aucun titre ni bouton n'y est coupé, même en fenêtre étroite (l'autotest le vérifie à 1180 px). Une carte du déroulé s'élargit à son titre ; un titre très long passe sur plusieurs lignes.
Les espaces Édition et Bible ne changent pas ; « Suivant » (→) prend PREVIEW partout.

**Caméras.** Les caméras du poste (intégrée, USB, iPhone par Continuity Camera quand il est à proximité avec le même compte Apple) paraissent en tête de la Piste 1 et dans la liste de l'incrustation. Au premier usage, **Autoriser les caméras** fait demander l'accord par macOS (Lyne montre les images sur les sorties, sans les enregistrer ni les envoyer ailleurs) ; refusé, l'accès se rouvre dans Réglages Système › Confidentialité et sécurité › Caméra. En **base** (Aperçu, Direct sur sa carte), une caméra remplace la diapositive : le texte et le média de la diapositive s'effacent, le bandeau, les titres, la bande défilante et les annonces restent par-dessus ; une diapositive envoyée ensuite la remplace. En **incrustation** (**PiP** sur sa carte, ou la liste de la carte Incrustation), elle passe sous tout texte, comme une vidéo. Une caméra débranchée ou un iPhone trop loin est refusé, avec la raison. Les caméras ne sont annoncées compatibles qu'après un essai réel sur votre matériel ; la capture se fait sans son.

**Téléphone avec Lyne Broadcast (appli Lyne).** Dans l'espace Régie, la carte **Lyne Broadcast** de la Piste 1 ouvre sa fenêtre : nommez la caméra (« Caméra 3 »), puis **Créer le QR**. Le téléphone, avec l'application Lyne Broadcast et sur le même réseau, scanne ce QR : il est appairé, reçoit son nom, et affiche son tally (bordure rouge quand la régie le met à l'antenne, verte quand il est dans PREVIEW). Le QR ne sert qu'une fois et expire au bout de 10 minutes ; **Annuler le QR** le rend inutilisable. La fenêtre liste les téléphones appairés (relié ou non, état, batterie, tally) ; **Retirer** coupe l'accès d'un téléphone, qui devra scanner un nouveau QR. La régie écoute alors sur le port 9443 du réseau local, avec sa propre clé, que le téléphone vérifie (décision 0003). Un téléphone Android envoie son image en **SRT direct** (comme Larix) : débit fixe réglé par la régie, image nette sur le Wi-Fi local, chiffrée par un mot de passe propre au téléphone ; Lyne l'écoute sur son port (9100, 9101…). Un iPhone passe par la passerelle (WebRTC) : au premier iPhone appairé, Lyne démarre sa **passerelle vidéo** (MediaMTX, installé une fois par `tools/fetch-mediamtx.sh` ; la fenêtre dit si elle est absente, prête ou en marche) ; le téléphone y envoie son image, chiffrée, et il apparaît dans la Piste 1 comme une caméra, grisée avec sa raison tant qu'il ne diffuse pas. **Retirer** demande un second clic pour confirmer. Essayé avec un téléphone simulé ; **pas encore avec un vrai téléphone** (l'application n'y est pas encore installée).

**Téléphone en SRT (même Wi-Fi).** Un téléphone peut envoyer sa caméra ou son écran à Lyne sur le réseau local, avec une appli qui sait parler SRT (par exemple Larix Broadcaster, iPhone ou Android). Dans l'espace Régie, la carte **Téléphone** de la Piste 1 ouvre la fenêtre des téléphones : **Ajouter** ouvre une écoute sur un port (9000 par défaut), avec une latence (200 ms ; plus haute sur un Wi-Fi chargé) et un mot de passe tiré au hasard. La fenêtre affiche l'adresse à saisir dans l'appli (connexion SRT en mode « caller », H.264 ou HEVC, une image clé par seconde) et le mot de passe. Le téléphone paraît ensuite comme une caméra : en base ou en incrustation, toujours sous le texte. Sa carte dit où il en est : en attente, reçu, figée, perdue, reconnexion, erreur (port déjà pris…). Une coupure brève garde l'image figée ; au-delà de 3 s, l'image est retirée ; le téléphone qui revient repasse tout seul. Tant qu'il n'envoie rien, il ne peut pas être envoyé à l'antenne (la raison est dite). Le son du téléphone n'est pas repris. Au premier usage, macOS peut demander d'autoriser les connexions entrantes de Lyne Studio. Aucun téléphone n'est annoncé compatible avant un essai réel sur votre réseau.

**Bandeau.** Un verset (ou une diapositive de texte) peut passer **en bandeau**, en bas de l'image, par-dessus ce qui est à l'antenne — une vidéo, un fond, plus tard une caméra — qui reste visible au-dessus. Dans l'espace Bible, le bouton à côté de « Clic = direct » choisit où vont les versets : **Plein écran** (ils remplacent ce qui est à l'antenne) ou **En bandeau** ; « Envoyer en direct » devient alors « Envoyer en bandeau ». Le choix est gardé d'une séance à l'autre. Le bandeau prend celui du thème (sinon un bandeau sombre par défaut), sans image ni vidéo. Tant qu'il est à l'antenne, « Bandeau ✕ » paraît dans le groupe Effacer : un clic le retire, la base reste. « Effacer texte » ne le touche pas ; « Effacer tout » le retire ; il revient avec une reprise après arrêt.

**Le texte toujours au-dessus des médias.** Sur toutes les sorties, aucun média ne recouvre un texte : dans une diapositive, les images et vidéos posées sur la scène passent sous ses textes, quel que soit leur ordre ; un bandeau, les titres, la bande défilante et les annonces passent au-dessus de tout média.

**Bande défilante.** « Bande défilante… » (onglet Annonces de la bibliothèque) ouvre ses réglages : les messages, un par ligne (« Mettre à jour les messages »), **Afficher** / **Retirer de l'antenne**, la vitesse (px/s), la taille, la place (en bas, en haut), la couleur du texte et de la bande, l'opacité de la bande. Elle passe au-dessus du contenu et sous les annonces, **indépendante des diapositives** : changer de diapositive ou de verset ne la fait ni sauter ni repartir. Une nouvelle liste de messages, envoyée pendant le défilement, part à la fin du passage en cours, derrière le dernier message ; changer la vitesse ne la fait pas sauter. Toutes les sorties la dessinent à la même place, sur une horloge commune. Tant qu'elle est à l'antenne, « Défilant ✕ » paraît dans le groupe Effacer de la barre de commande : un clic la retire (ses messages restent). « Effacer tout » la retire aussi ; elle revient avec une reprise après arrêt.

**Notes de régie.** Les notes de régie d'un élément (inspecteur) s'affichent sous sa ligne du déroulé, précédées de ✎ ; coupées, elles se lisent en entier au survol.

Un **média introuvable** est signalé par un bandeau rouge et dans le déroulé ; la diapositive s'affiche sans lui et l'application continue. « Relier » dans la bibliothèque de médias permet d'indiquer où se trouve le fichier.

Le bouton **Audio · caméra** (groupe Matériel, non piloté) est grisé : aucune console audio, aucun encodeur ni aucun commutateur vidéo n'est piloté par Lyne Studio — ni « muet programme », ni « caméra de secours ». Il le dit au survol et au clic.

## Télécommande

Bouton **Télécommande** : voir [le protocole](protocole-controle-local.md), [Lyne Remote](../apps/remote/README.md) et la [décision sur le transport](decisions/0001-transport-liaison-locale.md).

**Sur ce poste** (essais, navigateur de la régie) : **Démarrer le serveur**, puis ouvrez l'adresse affichée dans un navigateur du poste.

**Sur le réseau local** (téléphones, tablettes) : la liaison est obligatoirement chiffrée.

1. Dans « Certificat du poste », indiquez le nom DNS du poste, le chemin du certificat et celui de la clé privée, puis **Vérifier et enregistrer**. Le certificat doit venir d'une autorité reconnue des téléphones ; Lyne refuse un certificat auto-signé et ne demande jamais d'ignorer un avertissement. Seuls les chemins sont retenus, jamais le contenu de la clé.
2. Cochez **Ouvrir au réseau local, en liaison chiffrée**, puis **Démarrer le serveur**. Sans certificat valide, cette case est indisponible et le motif est affiché : Lyne n'ouvre jamais le réseau en clair.
3. Sur le téléphone, scannez le QR code (il porte un secret à usage unique), ou ouvrez l'adresse et saisissez le code de secours.
4. Un bandeau « approuver cet appareil ? » apparaît sur le poste : choisissez **Régisseur**, **Assistant**, **Lecture seule**, ou **Refuser**. Rien n'est permis avant.

**Télécommandes jumelées** : un appareil approuvé le reste après la fermeture de Lyne Studio. Pour chacun, vous pouvez le renommer, changer son rôle, accorder ou retirer une capacité précise (« Capacités… »), et le **révoquer** : sa session se ferme aussitôt et il ne peut plus se reconnecter. « Fermer toutes les sessions » déconnecte sans retirer les autorisations ; « Effacer les appareils révoqués » nettoie la liste.

| Rôle | Capacités par défaut |
| --- | --- |
| Lecture seule | Voir le direct, le déroulé et l'état des sorties |
| Assistant | Lecture + précédent, suivant, noir, sécurité |
| Régisseur | Assistant + démarrer, aller à un élément, effacer texte et média, lecture des médias |

L'usage sur téléphone réel n'a pas encore été essayé : voir le [protocole d'essai](phase-2/essai-telephones.md).

## Lyne Admin

Bouton **Lyne Admin** : partager les services de l'organisation entre ses postes. C'est facultatif : sans lien, ou sans réseau, le poste fonctionne exactement comme avant. Détails et limites : [synchronisation](synchronisation.md).

**Relier ce poste** (une fois) : indiquez l'adresse du serveur (en `https://`), connectez-vous avec un compte administrateur ou propriétaire de l'organisation, choisissez l'organisation, nommez le poste, puis **Inscrire ce poste**. Le mot de passe ne sert qu'à cela : il n'est ni gardé ni journalisé. Le poste reçoit sa propre clé, gardée dans le Trousseau ; macOS peut demander votre accord pour y accéder.

**Publier** : dans la liste des services, **Publier** envoie le contenu du service au serveur. Rien ne part tout seul. Sans réseau, la publication attend sur le poste (« En attente d'envoi ») et part dès que le serveur répond, même après un redémarrage.

**Recevoir** : les services publiés par les autres postes arrivent d'eux-mêmes dans la bibliothèque. Un service fermé que vous n'avez pas modifié suit le serveur. **Le service ouvert n'est jamais remplacé sans vous** : la révision reçue attend, avec un bouton **Appliquer** (annulable par Annuler), indisponible tant que le service est à l'antenne.

| État affiché | Ce que cela veut dire |
| --- | --- |
| Sur ce poste seulement | Jamais publié |
| Publié — révision N | Identique au serveur |
| Modifié depuis la révision N | À republier si vous voulez le partager |
| En attente d'envoi | Gardé sur le poste, partira au retour du serveur |
| Révision N reçue | Attend votre accord (service ouvert) |
| Conflit avec la révision N | Changé ici et sur le serveur : rien n'a été écrasé, à vous de choisir |
| Publication refusée | Le motif est affiché ; le service reste sur le poste |

**En cas de conflit** : **Garder ma version** la publie au-dessus de celle du serveur, qui reste dans l'historique ; **Prendre celle du serveur** met d'abord votre version de côté dans un service à part, puis installe celle du serveur.

**Délier ce poste** détruit sa clé et oublie le lien ; vos services restent. Pensez à révoquer aussi le poste dans Lyne Admin. Si l'organisation révoque le poste, il cesse de se synchroniser, le dit, et garde tout son travail.

**Les médias voyagent avec le service.** À la publication, les fichiers que cite le service (fonds, images, vidéos) sont envoyés avant lui ; sur les autres postes, ils arrivent après lui, sont vérifiés, puis passent le même test de lecture qu'à l'import. Sous chaque service, l'écran indique ce qui manque encore (« à recevoir », « pas encore sur le serveur », « illisible sur ce poste »…). À savoir :

- un média publié ne change plus : si vous remplacez le fichier d'une fiche déjà publiée, Lyne vous prévient et ne renvoie pas le nouveau ; importez-le comme un nouveau média ;
- une vidéo reçue pendant que l'écran est en veille attend que l'écran soit rallumé pour être contrôlée ;
- un gros fichier prend le temps de la liaison : le service n'est publié qu'une fois ses médias déposés ;
- **à l'antenne, aucun média n'est reçu ni repris automatiquement** : la liaison reste au direct, et l'écran indique « à recevoir une fois l'antenne rendue ». Si vous publiez vous-même un service pendant le direct, ses médias partent : évitez-le avec de gros fichiers si votre diffusion passe par la même liaison ;
- si un fichier manquait au moment de publier (disque débranché), il part de lui-même dès qu'il est de retour.

Les chants et les traductions bibliques de la bibliothèque, ainsi que les thèmes personnels, ne sont pas synchronisés ; l'export `.lyne-show` reste le moyen d'emporter un service avec ses thèmes.

Côté organisation, l'[interface web Lyne Admin](../apps/admin/README.md) permet de relire les services publiés et leur historique, de gérer les membres et leurs rôles, et de **révoquer un poste**. Elle ne pilote jamais le direct.

## Reprise après un arrêt

- Au lancement, le dernier service se rouvre.
- S'il était à l'antenne, un bandeau propose de **reprendre à la même diapositive**. Rien n'est envoyé à l'écran sans votre accord.
- La reprise rend aussi l'**état des calques** au moment de l'arrêt : un écran noir reste noir, la diapositive de sécurité reste affichée, un texte ou un média effacé le reste, et les annonces repartent si elles passaient. Le journal dit ce qui a été rendu.

## Emporter et sauvegarder

- **Fichier › Exporter le service (.lyne-show)…** : le service, ses thèmes personnels et ses médias dans un seul fichier ([format](formats/lyne-show.md)). L'import sur un autre poste n'écrase jamais rien.
- **Fichier › Sauvegarder la base de la bibliothèque…** : copie de la base locale (services, chants, Bible, thèmes, réglages), sans les fichiers médias.
- Avant toute mise à niveau du format de la base, Lyne en fait une copie de sauvegarde à côté d'elle ; une base créée par une version plus récente est refusée sans être modifiée.

## Journal et état du poste

- **Affichage › Journal technique** : tout ce qui s'est passé, horodaté ; **Exporter…** l'écrit dans un fichier. Aucun mot de passe, jeton ou clé n'y est inscrit.
- La barre supérieure affiche la charge du processeur, la mémoire utilisée par Lyne et l'espace disque libre (en rouge quand il devient faible).
- **Veille des écrans** : tant qu'une sortie est ouverte ou qu'un service est à l'antenne, Lyne demande au Mac de garder ses écrans allumés ; la barre d'état en bas l'indique (« veille empêchée »). Dès qu'il n'y a plus ni sortie ni direct, le Mac retrouve sa mise en veille habituelle. Si le système refuse, ou sur une plateforme où Lyne ne sait pas le faire, un bandeau le dit : réglez alors la veille de l'écran sur « Jamais » le temps du direct. Fermer le capot ou demander la veille à la main reste possible : Lyne ne l'empêche pas.
- **Régie AV** : ports série détectés et connexion OBS en lecture seule (état du flux, scènes). Démarrer ou arrêter un flux viendra dans la suite de la Phase 2.

## Où sont les données

| Quoi | Où (macOS) |
| --- | --- |
| Base locale et médias copiés | `~/Library/Application Support/Lyne Presenter/Lyne Studio/bibliotheque/` |
| Journaux | `~/Library/Application Support/Lyne Presenter/Lyne Studio/journaux/` |
| Clé du poste (si relié à Lyne Admin) | Trousseau macOS de la session, non exportable |

Rien n'est envoyé hors du poste : ni compte, ni cloud, ni télémétrie.
