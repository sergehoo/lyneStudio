#!/usr/bin/env python3
"""Génère samples/bible/exemple.lyne-bible.json.

Ce fichier NE CONTIENT AUCUN TEXTE BIBLIQUE : chaque « verset » est une phrase
fictive qui rappelle sa propre référence. Il sert uniquement à essayer
l'import, la recherche et la mise en diapositives de Lyne Presenter.

Usage : python3 tools/make-bible-sample.py
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
TARGET = ROOT / "samples" / "bible" / "exemple.lyne-bible.json"

# (identifiant OSIS, nom affiché, nombre de chapitres, versets par chapitre)
BOOKS = [
    ("Gen", "Genèse", 2, 8),
    ("Ps", "Psaumes", 23, 6),
    ("John", "Jean", 3, 21),
    ("Rom", "Romains", 8, 10),
]


def verse(name, chapter, number):
    return (f"Texte fictif pour {name} {chapter}:{number} — phrase d'exemple "
            f"sans rapport avec un texte biblique, réservée aux essais.")


def main():
    document = {
        "format": "lyne-bible",
        "version": 1,
        "translation": {
            "id": "exemple-lyne",
            "name": "Traduction d'exemple (texte fictif)",
            "abbreviation": "EXEMPLE",
            "language": "fr",
            "source": "tools/make-bible-sample.py",
            "license": "Texte fictif créé pour les essais de Lyne Presenter, librement réutilisable.",
            "rightsStatus": "owned",
        },
        "books": [
            {
                "osis": osis,
                "name": name,
                "chapters": [[verse(name, c, v) for v in range(1, verses + 1)] for c in range(1, chapters + 1)],
            }
            for osis, name, chapters, verses in BOOKS
        ],
    }
    TARGET.parent.mkdir(parents=True, exist_ok=True)
    TARGET.write_text(json.dumps(document, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    total = sum(chapters * verses for _, _, chapters, verses in BOOKS)
    print(f"{TARGET.relative_to(ROOT)} : {len(BOOKS)} livres, {total} versets fictifs")


if __name__ == "__main__":
    main()
