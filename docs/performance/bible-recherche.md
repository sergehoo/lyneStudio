# Recherche biblique : mesures sur le corpus de référence

Rapport écrit par `lyne-bible-bench` (`tools/bible-bench.sh`) le 2026-12-11 12:39. Ne pas le modifier à la main : relancer la mesure.

- Machine : Mac16,12, Apple M4, 16 Go de mémoire
- Système : macOS Golden Gate (27.2.1)
- Qt 6.12.1, compilation publication (optimisée)
- Hors ligne : la mesure n'ouvre aucune connexion.

## Corpus

Trois traductions générées par `tools/make-bible-corpus.py` : la forme d'une Bible protestante (66 livres, 1 189 chapitres, 31 102 versets, un chapitre de 176 versets) remplie de **phrases générées sans aucun sens ni rapport avec un texte biblique** — mots courants et mots inventés tirés selon une loi de Zipf. Le générateur est déterministe : relancé, il redonne ces fichiers octet pour octet, ce que les empreintes ci-dessous permettent de vérifier.

| Fichier | Langue | Versets | Taille | Mots | Import | SHA-256 |
| --- | --- | --- | --- | --- | --- | --- |
| `corpus-a.lyne-bible.json` | fr | 31102 | 5.3 Mo | 737119 | 87.2 ms | `e694d87c75a81b1340486206b0353a3ab389f6ffe55202992501fd17063d26ea` |
| `corpus-b.lyne-bible.json` | fr | 31102 | 5.3 Mo | 734169 | 90.1 ms | `ef6df21b1a66577d158d7dc46d4a63908f38c4e928d4214e7720b24f1c7f6d99` |
| `corpus-c.lyne-bible.json` | en | 31102 | 5.3 Mo | 735807 | 82.5 ms | `ed1452c896822b665f5a28aeab35172ed8e4d90992004948091cecb57e2aec9c` |

## Objectifs et résultats

| Objectif | Mesure | Résultat |
| --- | --- | --- |
| Recherche par mots ≤ 100 ms (95 % des cas), une ou trois traductions | pire p95 : 4.24 ms (une), 12.4 ms (trois) | **atteint** |
| Résultat ≤ 150 ms après la dernière frappe (95 % des cas) | médiane 21.5 ms, p95 23.2 ms, max 23.6 ms | **atteint** |
| Fil de l'interface jamais bloqué plus de 50 ms pendant la frappe | plus long blocage : 3.63 ms | **atteint** |
| Référence lue et versets trouvés ≤ 20 ms (95 % des cas) | médiane 0.05 ms, p95 0.18 ms ; 2000/2000 complètes | **atteint** |

## Recherche par mots

Index en mémoire (`BibleIndex`), 30 mesures par demande après deux tours de chauffe, au plus 200 versets rendus. Les demandes sont choisies par leur rang de fréquence dans le corpus A : elles restent les mêmes d'une mesure à l'autre. Accents et capitales indifférents : vérifié. Une seule lettre ne lance pas de recherche (il en faut deux).

| Demande | Texte | Versets (A) | Médiane (ms) | p95 (ms) | Versets (A+B+C) | Médiane (ms) | p95 (ms) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| mot très fréquent (rang 1) | `dans` | 6124 | 3.35 | 3.54 | 12100 | 10.5 | 10.6 |
| mot fréquent (rang 30) | `cherche` | 1314 | 3.44 | 3.54 | 2734 | 10.6 | 12.1 |
| mot moyen (rang 300) | `cuttrindonm` | 258 | 3.41 | 3.47 | 258 | 10.4 | 10.6 |
| mot rare (rang 3 000) | `mesbranm` | 29 | 3.51 | 3.60 | 29 | 10.5 | 10.7 |
| deux mots | `cherche cuttrindonm` | 22 | 3.62 | 3.67 | 22 | 10.9 | 11.2 |
| trois mots | `elle lampe grallaubral` | 1 | 4.20 | 4.24 | 1 | 12.2 | 12.4 |
| accents et capitales indifférents | `LUMIERE` | 1087 | 3.44 | 3.52 | 2162 | 10.5 | 10.6 |
| expression entre guillemets | `"il vairporgronl pèmpro"` | 1 | 3.28 | 3.34 | 1 | 10.00 | 10.1 |
| deux lettres (début de frappe) | `ch` | 14048 | 2.80 | 2.82 | 38628 | 8.81 | 8.95 |
| absent du corpus | `zzqxw` | 0 | 3.61 | 3.67 | 0 | 10.9 | 11.1 |

## Index, frappe et références

- Chargement de l'index depuis la base locale (SQLite) : 297.6 ms pour les trois traductions (une fois, au premier besoin).
- Première recherche dans le fil de recherche, chargement de l'index compris : 228.5 ms.
- Frappe : 30 mots tapés lettre à lettre, une frappe toutes les 80 ms, dans les trois traductions, par `BibleSearch` (fil à part ; seule la dernière demande répond).
- Références : 2000 passages de 1 à 6 versets répartis dans tout le corpus, lus (`parseBiblePassage`) puis cherchés dans la base.
- Longue plage : « Psaumes 119 » (176 versets) mise en page à la taille du texte du thème par défaut en 106.9 ms : 155 diapositives, 0 réduite(s).

## Limites

- Une seule machine, celle indiquée plus haut ; un poste plus ancien sera plus lent.
- Texte généré : la répartition des mots imite une langue, pas une traduction réelle. Les traductions importées par une organisation peuvent donner d'autres chiffres.
- La mémoire occupée par l'index n'est pas mesurée ici.
