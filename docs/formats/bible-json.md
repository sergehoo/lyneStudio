# Format d'import des traductions bibliques (`lyne-bible`)

Lyne Studio **ne fournit aucune traduction biblique**. L'organisation importe celles qu'elle a le droit d'utiliser, dans le format JSON décrit ici, et déclare ce droit. L'import se fait dans la bibliothèque, onglet **Bible**.

Exemple : [`samples/bible/exemple.lyne-bible.json`](../../samples/bible/exemple.lyne-bible.json) — texte **fictif** généré par `tools/make-bible-sample.py`, sans rapport avec un texte biblique.

## Structure (version 1)

```json
{
  "format": "lyne-bible",
  "version": 1,
  "translation": {
    "id": "identifiant-stable",
    "name": "Nom complet de la traduction",
    "abbreviation": "ABRÉV",
    "language": "fr",
    "source": "d'où vient le fichier",
    "license": "licence ou autorisation",
    "rightsStatus": "licensed"
  },
  "books": [
    {
      "osis": "John",
      "name": "Jean",
      "chapters": [
        ["texte du verset 1", "texte du verset 2"],
        ["chapitre 2, verset 1"]
      ]
    }
  ]
}
```

| Champ | Obligatoire | Règle |
| --- | --- | --- |
| `format` | oui | Exactement `lyne-bible` |
| `version` | oui | `1` ; toute autre version est refusée |
| `translation.name` | oui | Nom affiché |
| `translation.id` | non | Identifiant stable ; réimporter le même identifiant remplace la traduction |
| `translation.abbreviation` | non | Affichée en légende des diapositives ; à défaut, les six premiers caractères du nom |
| `translation.language` | non | Code de langue (`fr`, `en`…) |
| `translation.source`, `license` | non | Provenance et licence, conservées avec la traduction |
| `translation.rightsStatus` | non | `owned`, `licensed`, `public-domain` ou `unknown`. Absent : Lyne avertit que le droit d'usage n'est pas renseigné |
| `books[].osis` | oui | Identifiant OSIS du livre (`Gen`, `Exod`, … `Matt`, `John`, … `Rev`) parmi les 66 livres reconnus ; un identifiant inconnu ou en double fait échouer l'import |
| `books[].name` | non | Nom du livre dans cette traduction ; à défaut, le nom français usuel |
| `books[].chapters` | oui | Liste de chapitres ; chaque chapitre est la liste de ses versets, dans l'ordre. Le verset 1 est le premier élément |

Un verset vide est accepté et ignoré à l'affichage. Une traduction partielle (quelques livres) est acceptée.

## Ce que fait l'import

- Le fichier est validé en entier avant toute écriture : une erreur n'importe rien et dit où elle se trouve (« Jean, chapitre 3 : une liste de versets est attendue »).
- Les versets sont enregistrés dans la base locale. La recherche par mots parcourt le texte de la traduction choisie (ou de toutes), sans Internet ; sa rapidité est [mesurée sur un corpus de référence](../performance/bible-recherche.md).
- `name`, `source`, `license` et `rightsStatus` sont affichés dans l'onglet Bible de la bibliothèque, dans l'espace Bible et, pour chaque passage du déroulé, dans l'inspecteur.
- À l'ajout au déroulé, un passage est découpé selon les réglages choisis (versets par diapositive au plus, un verset par ligne…) et la taille du texte de son thème : chaque diapositive tient sans réduction du texte ; un verset trop long est coupé en fin de phrase.
- Une référence se saisit librement : `Jean 3:16-18`, `Jn 3.16`, `John 3:16-4:2`, `1 Co 13:4-7, 13`, `Ps 23` (chapitre entier). Un passage hors de la traduction importée est refusé avec le motif.

## Convertir un module Bible SuperSearch

Un module « Bible SuperSearch » (archive contenant `verses.txt` au format `livre|chapitre|verset|texte|…` et `info.json`, ou son export JSON `{"metadata": …, "verses": [{book, chapter, verse, text}]}`) se convertit avec `tools/bible-supersearch-to-lyne.py`. Le texte reste celui du fichier : seules les marques de paragraphe `¶`, les balises HTML égarées et les espaces superflus sont retirés ; un verset manquant devient un verset vide et est signalé. `--strip-brackets` retire les crochets qui signalent les mots ajoutés par le traducteur (en italique dans les éditions imprimées, par exemple dans la Martin 1744) : les mots restent. Le droit d'usage se déclare avec `--rights` ; déclarez ce que vous savez, pas ce que le fichier affirme sans le vérifier.

```bash
python3 -I tools/bible-supersearch-to-lyne.py verses.txt louis-segond-1910.lyne-bible.json --id segond-1910 --name "Louis Segond 1910" --abbreviation LSG --language fr --source "segond_1910.zip (module Bible SuperSearch)" --license "Domaine public" --rights public-domain
```

Pour essayer un fichier sans toucher à la bibliothèque du poste, l'essai `tst_bible` l'importe dans une bibliothèque temporaire, par le même chemin que le bouton « Importer », et relit quelques passages :

```bash
LYNE_BIBLE_FILE="$PWD/louis-segond-1910.lyne-bible.json" QT_QPA_PLATFORM=offscreen build/macos-debug/apps/studio/tests/tst_bible aRealTranslationFileImportsWhenOneIsGiven
```

Mesures sur ce Mac : Louis Segond 1910 (31 102 versets) lecture 27 ms, import 70 ms, recherche par mot 2 ms ; Martin 1744 (31 103 versets) import 73 ms ; Ostervald révision 1996 (31 172 versets) import 63 ms ; recherche 3 ms.

## Limites

- Pas de mise en forme dans les versets (italique, notes, titres de section).
- Seul le canon de 66 livres est reconnu ; les livres deutérocanoniques ne sont pas pris en charge.
- Aucun convertisseur depuis d'autres formats (OSIS XML, USFM, Zefania) n'est fourni.
