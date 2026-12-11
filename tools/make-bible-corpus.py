#!/usr/bin/env python3
"""Génère le corpus de référence de Lyne pour mesurer la recherche biblique.

Ce corpus NE CONTIENT AUCUN TEXTE BIBLIQUE. Il reprend seulement la *forme* d'une
Bible protestante — 66 livres, leur nombre de chapitres, 31 102 versets en tout —
et remplit chaque verset de phrases générées : des mots français (ou anglais)
courants et des mots inventés, tirés selon une loi de Zipf comme dans une vraie
langue, avec virgules, points et majuscules. Les phrases n'ont aucun sens.

Trois « traductions » sont produites au format lyne-bible (docs/formats/bible-json.md) :
  corpus-a.lyne-bible.json   français, graine 1
  corpus-b.lyne-bible.json   français, graine 2 (autres phrases, même vocabulaire)
  corpus-c.lyne-bible.json   anglais,  graine 3

Le tirage n'utilise que random.Random(graine).random() : à graine égale, les
fichiers sont identiques octet pour octet d'une machine à l'autre. Leurs empreintes
SHA-256 sont publiées avec les mesures (docs/performance/bible-recherche.md).

Usage : python3 -I tools/make-bible-corpus.py --out build/bible-corpus
"""
import argparse
import bisect
import hashlib
import json
import math
import pathlib
import random

# Forme du canon : (OSIS, nom français, nom anglais, nombre de chapitres).
BOOKS = [
    ("Gen", "Genèse", "Genesis", 50), ("Exod", "Exode", "Exodus", 40), ("Lev", "Lévitique", "Leviticus", 27),
    ("Num", "Nombres", "Numbers", 36), ("Deut", "Deutéronome", "Deuteronomy", 34), ("Josh", "Josué", "Joshua", 24),
    ("Judg", "Juges", "Judges", 21), ("Ruth", "Ruth", "Ruth", 4), ("1Sam", "1 Samuel", "1 Samuel", 31),
    ("2Sam", "2 Samuel", "2 Samuel", 24), ("1Kgs", "1 Rois", "1 Kings", 22), ("2Kgs", "2 Rois", "2 Kings", 25),
    ("1Chr", "1 Chroniques", "1 Chronicles", 29), ("2Chr", "2 Chroniques", "2 Chronicles", 36), ("Ezra", "Esdras", "Ezra", 10),
    ("Neh", "Néhémie", "Nehemiah", 13), ("Esth", "Esther", "Esther", 10), ("Job", "Job", "Job", 42),
    ("Ps", "Psaumes", "Psalms", 150), ("Prov", "Proverbes", "Proverbs", 31), ("Eccl", "Ecclésiaste", "Ecclesiastes", 12),
    ("Song", "Cantique des cantiques", "Song of Songs", 8), ("Isa", "Ésaïe", "Isaiah", 66), ("Jer", "Jérémie", "Jeremiah", 52),
    ("Lam", "Lamentations", "Lamentations", 5), ("Ezek", "Ézéchiel", "Ezekiel", 48), ("Dan", "Daniel", "Daniel", 12),
    ("Hos", "Osée", "Hosea", 14), ("Joel", "Joël", "Joel", 3), ("Amos", "Amos", "Amos", 9),
    ("Obad", "Abdias", "Obadiah", 1), ("Jonah", "Jonas", "Jonah", 4), ("Mic", "Michée", "Micah", 7),
    ("Nah", "Nahum", "Nahum", 3), ("Hab", "Habacuc", "Habakkuk", 3), ("Zeph", "Sophonie", "Zephaniah", 3),
    ("Hag", "Aggée", "Haggai", 2), ("Zech", "Zacharie", "Zechariah", 14), ("Mal", "Malachie", "Malachi", 4),
    ("Matt", "Matthieu", "Matthew", 28), ("Mark", "Marc", "Mark", 16), ("Luke", "Luc", "Luke", 24),
    ("John", "Jean", "John", 21), ("Acts", "Actes", "Acts", 28), ("Rom", "Romains", "Romans", 16),
    ("1Cor", "1 Corinthiens", "1 Corinthians", 16), ("2Cor", "2 Corinthiens", "2 Corinthians", 13), ("Gal", "Galates", "Galatians", 6),
    ("Eph", "Éphésiens", "Ephesians", 6), ("Phil", "Philippiens", "Philippians", 4), ("Col", "Colossiens", "Colossians", 4),
    ("1Thess", "1 Thessaloniciens", "1 Thessalonians", 5), ("2Thess", "2 Thessaloniciens", "2 Thessalonians", 3),
    ("1Tim", "1 Timothée", "1 Timothy", 6), ("2Tim", "2 Timothée", "2 Timothy", 4), ("Titus", "Tite", "Titus", 3),
    ("Phlm", "Philémon", "Philemon", 1), ("Heb", "Hébreux", "Hebrews", 13), ("Jas", "Jacques", "James", 5),
    ("1Pet", "1 Pierre", "1 Peter", 5), ("2Pet", "2 Pierre", "2 Peter", 3), ("1John", "1 Jean", "1 John", 5),
    ("2John", "2 Jean", "2 John", 1), ("3John", "3 Jean", "3 John", 1), ("Jude", "Jude", "Jude", 1),
    ("Rev", "Apocalypse", "Revelation", 22),
]
TOTAL_VERSES = 31102
LONGEST_CHAPTER = ("Ps", 119, 176)   # le plus long chapitre, pour mesurer la mise en page d'une longue plage

# Mots courants, du plus fréquent au moins fréquent (leur rang fixe leur fréquence).
FRENCH = """
et le la de les des il un une à dans qui que pour sur son sa ses du au aux par ne pas plus avec tout
ce cette mais comme leur leurs elle ils elles nous vous je tu on est sont était fut sera dit fait
vient va prend donne voit garde porte marche chante parle répond appelle cherche trouve ouvre ferme
monte descend passe reste attend sait veut peut doit lumière chemin maison porte pain eau feu terre
ciel mer vent pluie nuit jour matin soir aube heure année temps monde ville village champ jardin
montagne colline rivière source puits pierre rocher arbre vigne figuier olivier blé grain moisson
semeur berger brebis troupeau agneau cheval âne chameau oiseau colombe poisson filet barque rive
sentier route pont muraille tour place marché table coupe lampe huile sel vin miel lait fruit fleur
herbe racine branche feuille ombre nuage étoile soleil lune vallée désert sable poussière cendre
roi reine prince serviteur maître voisin ami frère sœur père mère fils fille enfant vieillard femme
homme peuple foule voyageur marchand pêcheur veilleur gardien messager scribe juge soldat artisan
cœur main pied tête œil visage voix parole chant prière promesse alliance repos joie paix force
grâce sagesse justice vérité bonté mémoire espérance silence colère peine larme sourire courage
grand petit nouveau ancien premier dernier beau bon fidèle sage juste fort doux humble léger lourd
clair sombre haut profond large étroit long court vieux jeune riche pauvre plein vide calme vif
ensemble alors encore toujours jamais aujourd'hui demain hier ici là-bas loin près devant derrière
sous entre vers contre depuis pendant après avant ainsi donc car quand lorsque pourtant enfin
""".split()
ENGLISH = """
and the of to in a that he it his was for on with as they at by be this from not but all were
which she her you we their there one when so them would will said came went took gave saw kept
light way house gate bread water fire land sky sea wind rain night day morning evening dawn hour
year time world city village field garden mountain hill river spring well stone rock tree vine
fig olive wheat grain harvest sower shepherd sheep flock lamb horse donkey camel bird dove fish
net boat shore path road bridge wall tower square market table cup lamp oil salt wine honey milk
fruit flower grass root branch leaf shadow cloud star sun moon valley desert sand dust ash king
queen prince servant master neighbour friend brother sister father mother son daughter child elder
woman man people crowd traveller merchant fisher watchman keeper messenger scribe judge soldier
heart hand foot head eye face voice word song prayer promise covenant rest joy peace strength grace
wisdom justice truth kindness memory hope silence anger sorrow tear smile courage great small new
old first last fair good faithful wise just strong gentle humble light heavy clear dark high deep
wide narrow long short young rich poor full empty calm quick together then again always never
today tomorrow here there far near before behind under between toward against since during after
""".split()
# Noms propres inventés, qui ne désignent personne.
NAMES = ["Arvelin", "Taméa", "Orsande", "Belior", "Quenade", "Ilmaros", "Sévrine", "Doruan", "Paliska", "Ténor",
         "Valmire", "Ostrévie", "Calanthe", "Murgane", "Elsior", "Nordève"]

ONSETS = ["b", "br", "c", "ch", "d", "f", "g", "gr", "j", "l", "m", "n", "p", "pr", "r", "s", "t", "tr", "v", "pl", "cl"]
VOWELS = ["a", "e", "i", "o", "u", "é", "è", "ou", "ai", "an", "on", "in", "eu", "au"]
CODAS = ["", "", "", "l", "r", "s", "n", "t", "m"]


class Draw:
    """Tirages faits uniquement de random() : identiques d'une version de Python à l'autre."""

    def __init__(self, seed):
        self.rng = random.Random(seed)

    def unit(self):
        return self.rng.random()

    def below(self, n):
        return min(n - 1, int(self.unit() * n))

    def pick(self, items):
        return items[self.below(len(items))]


def invented_words(count, seed):
    draw = Draw(seed)
    words, seen = [], set()
    while len(words) < count:
        syllables = 2 + draw.below(2)
        word = "".join(draw.pick(ONSETS) + draw.pick(VOWELS) + draw.pick(CODAS) for _ in range(syllables))
        if word not in seen and len(word) >= 4:
            seen.add(word)
            words.append(word)
    return words


def vocabulary(common, seed):
    # Les mots courants d'abord, puis une longue traîne de mots inventés : environ 9 000 formes.
    words = list(dict.fromkeys(common)) + invented_words(9000, seed)
    cumulative, total = [], 0.0
    for rank in range(len(words)):
        total += 1.0 / (rank + 2.7)
        cumulative.append(total)
    return words, cumulative


def chapter_sizes(draw):
    # Nombre de versets par chapitre : tiré autour de 26, puis ajusté pour arriver exactement à 31 102.
    sizes = {}
    for osis, _, _, chapters in BOOKS:
        for chapter in range(1, chapters + 1):
            sizes[(osis, chapter)] = max(2, min(80, int(8 + -math.log(1.0 - draw.unit()) * 18)))
    sizes[(LONGEST_CHAPTER[0], LONGEST_CHAPTER[1])] = LONGEST_CHAPTER[2]
    keys = [key for key in sizes if key != (LONGEST_CHAPTER[0], LONGEST_CHAPTER[1])]
    difference = TOTAL_VERSES - sum(sizes.values())
    while difference != 0:
        key = keys[draw.below(len(keys))]
        step = 1 if difference > 0 else -1
        if 2 <= sizes[key] + step <= 80:
            sizes[key] += step
            difference -= step
    return sizes


def verse_text(draw, words, cumulative):
    length = 6 + min(84, int(-math.log(1.0 - draw.unit()) * 18))
    parts = []
    capital = True
    for index in range(length):
        if draw.unit() < 0.012:
            word = draw.pick(NAMES)
        else:
            word = words[bisect.bisect_left(cumulative, draw.unit() * cumulative[-1])]
            if capital:
                word = word[0].upper() + word[1:]
        capital = False
        last = index == length - 1
        roll = draw.unit()
        if last:
            word += "." if roll < 0.85 else "!"
        elif roll < 0.11:
            word += ","
        elif roll < 0.135:
            word += "."
            capital = True
        elif roll < 0.145:
            word += " ;"
        elif roll < 0.15:
            word += " :"
        parts.append(word)
    return " ".join(parts)


def translation(letter, language, seed, sizes):
    draw = Draw(seed)
    words, cumulative = vocabulary(FRENCH if language == "fr" else ENGLISH, 1000 + seed)
    books = []
    for osis, french, english, chapters in BOOKS:
        books.append({
            "osis": osis,
            "name": french if language == "fr" else english,
            "chapters": [[verse_text(draw, words, cumulative) for _ in range(sizes[(osis, chapter)])]
                         for chapter in range(1, chapters + 1)],
        })
    return {
        "format": "lyne-bible",
        "version": 1,
        "translation": {
            "id": f"lyne-corpus-{letter}",
            "name": f"Corpus de référence Lyne {letter.upper()} (texte généré)",
            "abbreviation": f"CRL-{letter.upper()}",
            "language": language,
            "source": f"tools/make-bible-corpus.py, graine {seed}",
            "license": "Texte généré automatiquement, sans rapport avec un texte biblique ; librement réutilisable.",
            "rightsStatus": "owned",
        },
        "books": books,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--out", required=True, help="dossier où écrire les trois fichiers")
    target = pathlib.Path(parser.parse_args().out)
    target.mkdir(parents=True, exist_ok=True)
    assert sum(book[3] for book in BOOKS) == 1189 and len(BOOKS) == 66
    sizes = chapter_sizes(Draw(7))
    assert sum(sizes.values()) == TOTAL_VERSES
    for letter, language, seed in (("a", "fr", 1), ("b", "fr", 2), ("c", "en", 3)):
        document = translation(letter, language, seed, sizes)
        data = (json.dumps(document, ensure_ascii=False, separators=(",", ":")) + "\n").encode("utf-8")
        path = target / f"corpus-{letter}.lyne-bible.json"
        path.write_bytes(data)
        words = sum(len(v.split()) for b in document["books"] for c in b["chapters"] for v in c)
        print(f"{path.name}  {len(data) / 1e6:.1f} Mo  {TOTAL_VERSES} versets  {words} mots  "
              f"sha256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()
