#!/usr/bin/env python3
"""Convertit un module « Bible SuperSearch » (fichier verses.txt : livre|chapitre|verset|texte|…, livres numérotés
de 1 à 66 dans l'ordre protestant) au format lyne-bible v1, importable dans Lyne Studio (Bibliothèque › Bible).

Accepte aussi l'export JSON de ces modules ({"metadata": …, "verses": [{book, chapter, verse, text}]}).
Le texte n'est pas modifié, sauf : marques de paragraphe ¶ et balises HTML retirées, espaces répétés réduits,
espace avant une ponctuation retiré ; avec --strip-brackets, les crochets qui signalent les mots ajoutés par le
traducteur (imprimés en italique dans les éditions papier) sont retirés, les mots restent. Les versets manquants deviennent des versets vides (ignorés à l'affichage) et sont signalés.
Ne convertissez qu'une traduction que vous avez le droit d'utiliser, et déclarez ce droit (--rights).

Exemple :
  python3 -I tools/bible-supersearch-to-lyne.py verses.txt louis-segond-1910.lyne-bible.json \
      --id segond-1910 --name "Louis Segond 1910" --abbreviation LSG --language fr \
      --source "segond_1910.zip (module Bible SuperSearch)" --license "Domaine public" --rights public-domain
"""
import argparse, json, re, sys

OSIS = ("Gen Exod Lev Num Deut Josh Judg Ruth 1Sam 2Sam 1Kgs 2Kgs 1Chr 2Chr Ezra Neh Esth Job Ps Prov Eccl Song "
        "Isa Jer Lam Ezek Dan Hos Joel Amos Obad Jonah Mic Nah Hab Zeph Hag Zech Mal Matt Mark Luke John Acts Rom "
        "1Cor 2Cor Gal Eph Phil Col 1Thess 2Thess 1Tim 2Tim Titus Phlm Heb Jas 1Pet 2Pet 1John 2John 3John Jude Rev").split()

def rows(source):
    """(numéro de ligne, livre, chapitre, verset, texte) depuis verses.txt ou l'export JSON."""
    if source.lower().endswith(".json"):
        with open(source, encoding="utf-8") as handle:
            data = json.load(handle)
        for number, verse in enumerate(data.get("verses", []), 1):
            yield number, int(verse["book"]), int(verse["chapter"]), int(verse["verse"]), str(verse.get("text", ""))
        return
    for number, line in enumerate(open(source, encoding="utf-8"), 1):
        line = line.rstrip("\n")
        if not line or line.startswith("#"):
            continue
        parts = line.split("|")
        if len(parts) < 4:
            sys.exit(f"ligne {number} : colonnes manquantes")
        yield number, int(parts[0]), int(parts[1]), int(parts[2]), parts[3]

def main(source, output, translation, strip_brackets=False):
    books = {}
    count = 0
    for number, book, chapter, verse, raw in rows(source):
        text = re.sub(r"<[^>]*>", " ", raw.replace("¶", " "))
        if strip_brackets:
            text = re.sub(r"[\[\]{}]", "", text)
        text = re.sub(r"\s+", " ", text).strip()
        text = re.sub(r"\s+([,.;:!?])", r"\1", text)   # « troupe [des pillards] , car » → « …], car »
        if not 1 <= book <= 66:
            sys.exit(f"ligne {number} : livre {book} hors des 66 livres")
        chapters = books.setdefault(book, {})
        verses = chapters.setdefault(chapter, {})
        if verse in verses:
            sys.exit(f"ligne {number} : verset {book}:{chapter}:{verse} en double")
        verses[verse] = text
        count += 1
    gaps = []
    out_books = []
    for book in range(1, 67):
        if book not in books:
            sys.exit(f"livre {book} ({OSIS[book - 1]}) absent")
        chapters = books[book]
        if sorted(chapters) != list(range(1, max(chapters) + 1)):
            sys.exit(f"{OSIS[book - 1]} : chapitres non contigus")
        out_chapters = []
        for chapter in range(1, max(chapters) + 1):
            verses = chapters[chapter]
            last = max(verses)
            missing = [v for v in range(1, last + 1) if v not in verses]
            gaps += [f"{OSIS[book - 1]} {chapter}:{v}" for v in missing]
            out_chapters.append([verses.get(v, "") for v in range(1, last + 1)])
        out_books.append({"osis": OSIS[book - 1], "chapters": out_chapters})
    document = {
        "format": "lyne-bible",
        "version": 1,
        "translation": translation,
        "books": out_books,
    }
    with open(output, "w", encoding="utf-8") as handle:
        json.dump(document, handle, ensure_ascii=False, separators=(",", ":"))
    print(f"{count} versets, 66 livres, {sum(len(b['chapters']) for b in out_books)} chapitres ; versets vides ajoutés : {len(gaps)}"
          + (f" ({', '.join(gaps[:12])}{'…' if len(gaps) > 12 else ''})" if gaps else ""))

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Module Bible SuperSearch → lyne-bible v1")
    parser.add_argument("source", help="verses.txt du module, ou son export JSON")
    parser.add_argument("output", help="fichier .lyne-bible.json à écrire")
    parser.add_argument("--id", required=True, help="identifiant stable (réimporter le même remplace la traduction)")
    parser.add_argument("--name", required=True, help="nom affiché")
    parser.add_argument("--abbreviation", default="", help="abréviation affichée en légende")
    parser.add_argument("--language", default="fr")
    parser.add_argument("--source", dest="origin", default="", help="provenance du fichier")
    parser.add_argument("--license", default="", help="licence ou autorisation")
    parser.add_argument("--rights", required=True, choices=["owned", "licensed", "public-domain", "unknown"])
    parser.add_argument("--strip-brackets", action="store_true", help="retirer les crochets des mots ajoutés par le traducteur")
    args = parser.parse_args()
    main(args.source, args.output, {
        "id": args.id, "name": args.name, "abbreviation": args.abbreviation, "language": args.language,
        "source": args.origin, "license": args.license, "rightsStatus": args.rights,
    }, args.strip_brackets)
