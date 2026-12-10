"""Forme canonique JSON : le serveur réécrit à l'octet près ce que Lyne Studio lui envoie.

Les vecteurs de docs/api/canonical-json-vectors.json sont produits par le
client C++ (apps/studio/tests/tst_canonical_json.cpp, qui les relit aussi).
Si le serveur relisait l'un de ces textes puis le réécrivait autrement, il
calculerait une autre empreinte et rejetterait la publication.
"""
import json
import random
from pathlib import Path

from django.test import SimpleTestCase

from core.models import canonical_json, checksum_of

VECTORS = Path(__file__).resolve().parents[4] / "docs" / "api" / "canonical-json-vectors.json"


class CanonicalJsonTests(SimpleTestCase):
    def test_what_the_station_writes_is_rewritten_identically(self):
        vectors = json.loads(VECTORS.read_text(encoding="utf-8"))["vectors"]
        self.assertGreaterEqual(len(vectors), 15)
        for vector in vectors:
            with self.subTest(vector["name"]):
                self.assertTrue(vector["canonical"], "vecteur non généré")
                document = json.loads(vector["canonical"])
                self.assertEqual(canonical_json(document), vector["canonical"])
                self.assertEqual(checksum_of(document), vector["checksum"])
                # Le texte d'origine et sa forme canonique décrivent le même document.
                self.assertEqual(self._normalized(json.loads(vector["input"], strict=False)), self._normalized(document))

    def test_canonical_form_is_stable_and_order_independent(self):
        document = {"b": [1, 2.5, {"z": None, "a": "é"}], "a": True}
        shuffled = {"a": True, "b": [1, 2.5, {"a": "é", "z": None}]}
        self.assertEqual(canonical_json(document), '{"a":true,"b":[1,2.5,{"a":"é","z":null}]}')
        self.assertEqual(checksum_of(document), checksum_of(shuffled))
        self.assertEqual(canonical_json(json.loads(canonical_json(document))), canonical_json(document))

    def test_decimal_numbers_round_trip_on_random_values(self):
        # Garde-fou : la forme canonique d'un décimal, relue puis réécrite, ne bouge pas.
        generator = random.Random(20261210)
        for _ in range(2000):
            value = generator.uniform(-1, 1) * 10 ** generator.randint(-12, 12)
            text = canonical_json({"v": value})
            self.assertEqual(canonical_json(json.loads(text)), text)

    @staticmethod
    def _normalized(value):
        """Compare les documents à la valeur près : 1.0 et 1 désignent le même nombre, un substitut isolé est ignoré."""
        if isinstance(value, dict):
            return {key: CanonicalJsonTests._normalized(item) for key, item in value.items()}
        if isinstance(value, list):
            return [CanonicalJsonTests._normalized(item) for item in value]
        if isinstance(value, float) and value == int(value) and abs(value) < 1e300:
            return int(value)
        if isinstance(value, str):
            return "".join(character for character in value if not 0xD800 <= ord(character) <= 0xDFFF)
        return value
