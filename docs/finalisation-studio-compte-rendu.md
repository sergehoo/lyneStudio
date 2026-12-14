# Compte rendu — finalisation de Lyne Studio (plan révisé, P0 à P6)

Branche `phase-2`, rien de poussé. Ce compte rendu clôt la stabilisation (P6), dernière étape du plan révisé du 11 décembre 2026. Lyne Admin, Lyne Remote et Lyne Audience n'ont pas été étendus pendant ce plan ; aucune intégration audio, caméra, streaming matériel, NDI ou LED n'a été ajoutée.

## En bref

| Étape | Commit | État |
| --- | --- | --- |
| P0 — Aperçu réel et états des sorties | `f1452ef`, `e34a6e4` | Fait |
| P1 — Timeline multipiste | `5ac91c0`, `339d768` | Fait |
| P2 — Éditeur de diapositives, puis ergonomie | `f43da7f`, `504db83` | Fait |
| P3 — Médias | `5ecfea4` | Fait |
| P4 — Import PowerPoint | `1d9b901` | Fait — aucun vrai fichier `.pptx` essayé (voir plus bas) |
| P5 — Bible de régie | `5cde4e6` | Fait |
| P6 — Stabilisation | `016ad9c`, puis ce lot | Fait, avec les limites listées plus bas |

## Acceptation globale (P6)

Chaque point est vérifié par l'autotest de bout en bout (`tools/selftest-macos.sh`) sur la vraie application, avec deux écrans virtuels : « Lyne Sim LED » (Assemblée, 1920 × 1080) et un retour scène (1280 × 720).

| Critère du plan | Comment c'est vérifié |
| --- | --- |
| Service avec chant, annonce, média, présentation et passage biblique | Service d'essai complet : chant, passage biblique importé, image, vidéo, annonce, séquence de montage, présentation PowerPoint, compte à rebours |
| Composer puis diffuser une séquence multipiste (image, vidéo, texte, son superposés selon le curseur) | Sur la vraie sortie : image arrivée à 1 s par-dessus la vidéo, texte animé par images clés (opacité 0,6 mesurée à 2,6 s pour 0,6 attendu), titre à 3,2 s, son ; écart maximal entre les lecteurs et l'horloge mesuré (≈ 100 ms, recalage au-delà de 120 ms) ; Noir sans arrêter la lecture |
| Prévisualiser chaque élément, le mettre en direct, revenir en arrière | Chaque sorte d'élément prévisualisée sans toucher l'antenne, mise en direct, vue sur la sortie, puis retour en arrière |
| Récupérer après débranchement d'écran | Pendant le direct, l'écran virtuel de l'Assemblée disparaît puis revient : avertissement, plus de « EN DIRECT » pendant la coupure, régie utilisable, service et programme conservés, sortie rétablie, « EN DIRECT » seulement après confirmation |
| Fermer puis relancer sans perdre le déroulé | Relance après un arrêt brutal (programme tué) et après une fermeture normale : même déroulé, séquence et médias liés compris, reprise proposée sans rien envoyer à l'écran |
| Plusieurs tailles de fenêtre et résolutions, aucun libellé important coupé | Fenêtre de 1180 × 720 à 1920 × 891 (hauteur bornée par l'écran de ce Mac), aucun libellé de commande coupé ; sortie à 1920 × 1080 puis 1280 × 720, même composition, texte entier ; l'inspecteur ne déborde plus de sa largeur |
| Toute commande rapporte un résultat réel ; aucune simulation présentée comme matériel certifié | Chaque commande grisée dit pourquoi (audit du parcours) ; la télécommande ne confirme jamais un échec comme un succès ; le simulateur OBS est annoncé « Simulateur — non certifié » ; « Audio · caméra » est grisé : rien n'est piloté |

Intégration demandée par P6 : calques Noir, Sécurité, effacer texte, média, annonces et tout ; conducteur (sections et éléments) ; raccourcis du direct, chacun essayé au clavier ; retour scène ; notes et états de lecture.

## Ce que ce dernier lot ajoute

- **État de lecture partagé.** Un seul état (`RegieView`) pour le média ou la séquence au programme, lu par la barre de commande, le déroulé et le retour scène.
- **Déroulé.** La ligne au programme dit où en est la lecture, le temps qui reste en tête (« ▶ −0:03 · En lecture », « ❚❚ −0:02 · En pause », « ■ Terminé »). Les notes de régie s'affichent sous la ligne de leur élément (✎), entières au survol : elles se lisaient jusque-là seulement dans l'inspecteur.
- **Retour scène.** Pendant une vidéo, un son ou une séquence, l'orateur voit son état et le temps qui reste (« MÉDIA · EN LECTURE −0:02 »).
- **Apparition d'un titre de séquence, mesurée.** Le relevé « environ 200 ms de retard » de la timeline est remplacé par une mesure de bout en bout : le lecteur publie le titre 1 à 8 ms après son instant, et la première image affichée qui le contient arrive 15 ms plus tard, soit 16 et 23 ms au total sur deux passages (une à deux images à 60 Hz). L'autotest échoue désormais au-delà de 34 ms de publication ou de 50 ms de rendu.
- **Essais rendus robustes.** Deux vérifications du parcours de clics dépendaient du hasard : la frappe dans le dialogue de nom avant qu'il ait le clavier (corrigé aussi dans l'application : le champ reprend le clavier une fois le dialogue ouvert), et « Appliquer au direct » jugé sur une image rendue juste avant la retouche (la retouche paraît à la 3ᵉ image, ≈ 50 ms).

## Ce qui n'est pas fait ou pas vérifié

- **Aucune main humaine** n'a encore fait ces gestes : tout le parcours de la régie est fait par des clics et des touches simulés dans la vraie fenêtre.
- **Matériel réel** : le débranchement est celui d'un écran virtuel, pas d'un câble ; pas d'écran 4K, pas de vidéoprojecteur, pas d'autre Mac ; la sortie son n'est pas écoutée.
- **Charge** : plusieurs vidéos haute définition simultanées dans une séquence, sur une machine modeste, ne sont pas mesurées ; 1080p60 et 4K en lecture non plus.
- **PowerPoint** : aucun vrai fichier `.pptx` essayé (les fichiers personnels du dossier Documents n'ont pas été ouverts) ; LibreOffice absent du poste, l'import aplati est vérifié avec un convertisseur factice ; la mise en forme d'une partie d'un texte n'est pas reprise en morceaux `runs`.
- **Timeline** : pas de fondu enchaîné entre deux clips d'une même piste ; un décodage par clip vidéo ; la boucle d'un clip repart du début du fichier.
- **Intermittent, à élucider** : deux fois sur une dizaine de parcours, après « Appliquer au direct », la sortie n'a livré qu'une image en 3 s, identique à la précédente (le programme avait pourtant changé) ; l'essai `tst_output_tap` a aussi échoué une fois sous charge (essais en parallèle), puis réussi quatre fois. Les deux touchent la relecture des images de la sortie. L'étape du parcours note désormais l'objet déplacé et ses positions pour cerner la cause au prochain cas.
- **Lyne Admin** : la synchronisation reste « non essayée » dans l'autotest faute d'API d'essai (`tools/sync-e2e.sh` la prépare) ; la démonstration (`127.0.0.1:8010`, `127.0.0.1:5174`) n'a été ni arrêtée ni réinitialisée.

## Reproduire

```bash
cmake --preset macos-debug && cmake --build --preset macos-debug
```

```bash
cd build/macos-debug && ctest -j4
```

```bash
tools/selftest-macos.sh out/autotest
```

Résultats dans `out/autotest/` : `rapport.json` (dont `titleAppearance` dans l'étape de la séquence), `redemarrage/` et `interface/`, avec les captures.
