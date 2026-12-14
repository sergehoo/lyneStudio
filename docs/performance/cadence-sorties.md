# Cadence des sorties et retard du fil principal (phase 1)

Mesures faites par l'autotest (`tools/selftest-macos.sh`, étape « Charge mesurée ») sur ce Mac, avec deux écrans virtuels à 60 Hz : l'Assemblée en 1920 × 1080 et le retour scène en 1280 × 720, plus la fenêtre de régie.

## Ce qui est mesuré

- **`FrameClock`** (`src/outputs/FrameClock.*`) — pour chaque fenêtre, l'instant où chaque image est présentée (signal `frameSwapped`, fil de rendu). Pendant la mesure, chaque image en redemande une autre (rendu continu) : on mesure ce que la fenêtre tient, pas seulement ce qui bouge. Une image est « en retard » quand l'intervalle dépasse une période et demie de l'écran (période plafonnée à 60 images/s : un écran à 120 Hz n'est pas tenu à 120).
- **`MainThreadWatchdog`** (`src/core/MainThreadWatchdog.*`) — un fil à part poste un message au fil principal toutes les 10 ms et note le temps mis à le traiter. Un blocage du fil principal (lecture de fichier, calcul, attente) se voit comme un retard : au-delà de 50 ms, un clic ou un raccourci du direct répond en retard.
- Pour chaque mesure : la charge du Mac (moyenne sur 1 min) et le temps de calcul de Lyne, pour distinguer « Lyne est lent » de « le Mac était occupé ».

Trois scénarios : une mire **1080p à 60 images/s en boucle** au programme (`samples/media/lyne-mire-1080p60.mp4`, 6 s) ; **huit changements de diapositive** d'un chant, un toutes les 600 ms (5 s) ; un **titre animé** (ouverture de prédication, 3 s).

## Seuils

| Niveau | Par fenêtre | Fil principal |
| --- | --- | --- |
| **Garde-fou** (échoue l'essai) | ≥ 45 images/s, 99ᵉ centile ≤ 50 ms, aucune image > 100 ms | 99ᵉ centile ≤ 40 ms, aucun retard > 150 ms |
| **Objectif** (noté dans le rapport) | 99ᵉ centile ≤ 25 ms (une période et demie ; à 60 i/s régulières il vaut 20 à 21 ms), ≤ 1 % d'images en retard, aucune > 50 ms | aucun retard > 50 ms |

Un garde-fou manqué est remesuré une fois (scène remise au départ) ; l'échec ne compte que si les deux essais le manquent, et les deux sont gardés dans `rapport.json`.

## Mesures (décembre 2026, cinq passages)

| Scénario | Cadence par fenêtre | Images en retard | 99ᵉ centile | Pire image | Fil principal (99ᵉ / max) |
| --- | --- | --- | --- | --- | --- |
| Vidéo 1080p60 en boucle | 56 à 60 i/s | **0 % à 22 %** selon le passage | 20 à 34 ms | 20 à 73 ms | 4 à 15 ms / 5 à 45 ms |
| Transitions enchaînées | 58 à 59 i/s | 2 à 3 % | 34 à 45 ms | 45 à 67 ms | 26 à 31 ms / 38 à 44 ms |
| Titre animé | 50 à 60 i/s | 0 à 14 % | 20 à 120 ms | 21 à 295 ms | 3 à 201 ms / 8 à 224 ms |

Dernier passage (charge du Mac 2,1 à 2,3, Lyne 43 à 51 % d'un cœur) : vidéo 60 i/s sur les trois fenêtres sans image en retard ; transitions p99 40 à 42 ms, pire image 55 ms ; titre animé 60 i/s, p99 20 à 21 ms.

## Ce que cela dit

- **Changer de diapositive coûte 30 à 45 ms au fil principal**, et retarde deux ou trois images à chaque changement (p99 autour de 40 ms pendant les transitions). Cible des phases suivantes : préparer la diapositive suivante hors du fil principal.
- **La vidéo 1080p60 n'a pas une cadence stable** : d'un passage à l'autre, de 0 % à 22 % d'images en retard sur l'Assemblée et le retour scène. Les images vidéo passent par le fil principal et la mémoire centrale (NV12) avant d'être chargées dans chaque fenêtre : c'est l'objet de la phase 3.
- **Le titre animé** est fluide la plupart du temps (60 i/s, p99 ≈ 20 ms), mais un passage a montré le fil principal bloqué jusqu'à 224 ms : la charge du Mac et le temps de calcul de Lyne, désormais notés, diront s'il s'agit de Lyne.

## Défauts corrigés pendant cette phase

- **Relecture de l'image de sortie** (`OutputTap`) : une image en cours de relecture au moment où plus personne ne regardait était encore livrée. Reproduit 2 fois sur 36 sous charge, puis 0 sur 36 après correction.
- **Essai `tst_output_tap`** : la première image relue pouvait précéder l'ajustement du contenu quand le système replaçait la fenêtre sous charge (4 sur 36) ; l'essai attend désormais l'image qui couvre la fenêtre (0 sur 36).
