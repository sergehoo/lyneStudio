# Format texte des chants

Lyne Studio importe un chant depuis du texte brut : collé dans la fenêtre « Chant », ou lu depuis un fichier `.txt` en UTF-8. Le même format sert à l'édition : un chant enregistré se réaffiche sous cette forme.

Exemple complet, original et librement réutilisable : [`samples/chants/chant-exemple.txt`](../../samples/chants/chant-exemple.txt).

```
Titre: Nom du chant
Auteur: Prénom Nom
Copyright: mention de droits
Source: d'où vient le texte
Licence: licence ou numéro d'autorisation

Couplet 1
première ligne
deuxième ligne

Refrain
première ligne du refrain

Couplet 2
…

Refrain
```

## Règles

- **En-têtes** (facultatifs, en tête de texte, un par ligne, `Nom: valeur`) : `Titre`, `Auteur`, `Copyright`, `Source`, `Licence`. Les équivalents anglais `Title`, `Author`, `License` sont compris. Sans titre, Lyne le signale et demande de le saisir.
- **Blocs** : séparés par une ligne vide. Un bloc est une section du chant.
- **Intitulé de section** : première ligne du bloc si elle désigne une section — `Couplet`, `Strophe`, `Refrain`, `Pont`, `Pré-refrain`, `Intro`, `Fin`, `Coda`, `Tag`, ou leurs équivalents anglais (`Verse`, `Chorus`, `Bridge`, `Pre-chorus`, `Outro`), suivis ou non d'un numéro. Les formes `[Refrain]` et `Pont :` sont acceptées. Casse et accents sont ignorés.
- **Bloc sans intitulé** : devient un couplet numéroté à la suite.
- **Reprise** : un intitulé seul, sans paroles (`Refrain`), rejoue la section de ce nom déjà définie. `Refrain` seul reprend le dernier refrain, numéroté ou non. Une reprise introuvable est signalée.
- **Ordre de présentation** : celui du texte, reprises comprises.
- **Deux sections de même intitulé avec des paroles différentes** : la seconde est renommée (`Refrain (2)`) pour rester distincte.

## Découpage en diapositives

À l'ajout au déroulé, chaque section donne une diapositive par tranche de quatre lignes (ce nombre n'est pas encore réglable dans l'interface). L'auteur et la mention de droits figurent en légende de la première diapositive. Les diapositives restent ensuite modifiables une à une.

## Droits

Lyne ne fournit aucune parole de chant. À l'import, l'opérateur déclare le statut des droits (`owned` contenu de l'organisation, `licensed` sous licence, `public-domain` domaine public, `unknown` non renseigné). Ce statut suit le chant dans la bibliothèque, dans le déroulé et dans les paquets `.lyne-show`.
