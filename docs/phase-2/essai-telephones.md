# Protocole d'essai de la télécommande sur téléphones réels

À dérouler par le propriétaire du projet. C'est le premier livrable de l'étape 2.1 : la [décision de transport](../decisions/0001-transport-liaison-locale.md) en dépend.

Durée indicative : une demi-journée, plus le délai d'obtention du certificat.

## Ce qu'il faut réunir

| | Élément | Remarque |
| --- | --- | --- |
| 1 | Un nom de domaine que vous contrôlez | Par exemple `mon-eglise.org`, avec un sous-domaine pour le poste : `regie.mon-eglise.org` |
| 2 | Un certificat pour ce nom, émis par une autorité **publique** | Chaîne complète au format PEM (certificat du poste puis intermédiaires) et clé privée PEM sans mot de passe |
| 3 | Le poste Lyne Studio sur le réseau de la régie | Avec une adresse IP fixe ou réservée |
| 4 | Un enregistrement de nom faisant pointer `regie.mon-eglise.org` vers l'adresse **locale** du poste | Chez votre hébergeur de noms, ou sur le serveur de noms du réseau local |
| 5 | Un iPhone (Safari) et un téléphone Android (Chrome), à jour | Notez les versions exactes |
| 6 | Lyne Remote compilée et Lyne Studio compilé | Voir [installation.md](../installation.md) |

Rangez la clé privée dans un fichier lisible par votre seul compte :

```bash
chmod 600 /chemin/vers/regie.key
```

Lyne Studio n'enregistre que le **chemin** de ces deux fichiers, jamais leur contenu.

## Mise en place sur le poste

1. Ouvrez **Télécommande** dans Lyne Studio.
2. Dans « Certificat du poste », renseignez le nom DNS, le chemin du certificat et celui de la clé, puis **Vérifier et enregistrer**.
   - Attendu : « Certificat vérifié par un essai réel et enregistré ».
   - En cas de refus, le motif est affiché (nom non couvert, certificat expiré, clé qui ne correspond pas, autorité inconnue de ce poste…). Notez-le tel quel.
3. Cochez **Ouvrir au réseau local, en liaison chiffrée**, puis **Démarrer le serveur**.
   - Attendu : « Réseau local, liaison chiffrée — wss://regie.mon-eglise.org:48620 » et un QR code.
   - macOS peut demander d'autoriser les connexions entrantes : acceptez, et notez que la question a été posée.

## Essais

Pour chaque essai, notez **réussi / échoué / non fait** et ce que le téléphone a affiché, mot pour mot en cas d'erreur.

### A. Parcours nominal (Internet disponible)

| № | Essai | Attendu | iPhone | Android |
| --- | --- | --- | --- | --- |
| A1 | Scanner le QR code avec l'appareil photo | La page s'ouvre en `https://`, sans aucun avertissement de sécurité | | |
| A2 | Lire l'écran | « Approuvez sur le poste de régie » ; sur le poste, un bandeau nomme l'appareil | | |
| A3 | Approuver comme **Assistant** sur le poste | La télécommande affiche le direct, Précédent / Suivant, Noir et Sécurité | | |
| A4 | Appuyer sur **Suivant** | Le poste avance ; la télécommande affiche la nouvelle diapositive | | |
| A5 | Fermer l'onglet, rouvrir l'adresse | Connexion directe, sans nouveau jumelage | | |
| A6 | Sur le poste, **Révoquer** l'appareil | La télécommande revient à l'écran de jumelage avec « accès retiré » | | |
| A7 | Jumeler par le **code de secours** | Même parcours qu'avec le QR code | | |
| A8 | « Ajouter à l'écran d'accueil » | Indiquez si l'application s'installe et s'ouvre en plein écran | | |

### B. Réseau sans Internet

Coupez l'accès Internet du réseau (débranchez la liaison du routeur vers l'extérieur), **sans** éteindre le Wi-Fi.

| № | Essai | Attendu si l'option A tient | iPhone | Android |
| --- | --- | --- | --- | --- |
| B1 | Téléphone déjà jumelé : rouvrir la page | Elle s'ouvre et se connecte | | |
| B2 | Même essai après avoir redémarré le téléphone | Elle s'ouvre et se connecte | | |
| B3 | Téléphone jamais venu : scanner le QR code | La page s'ouvre | | |
| B4 | Piloter pendant dix minutes | Aucune coupure | | |

Si B1 à B3 échouent avec une erreur de type « serveur introuvable », la résolution du nom dépend d'Internet sur ce réseau : c'est le point dur décrit dans la décision.

### C. Changement d'adresse du poste

| № | Essai | Attendu |
| --- | --- | --- |
| C1 | Donner au poste une autre adresse IP locale, sans toucher à l'enregistrement de nom | La télécommande ne joint plus le poste (normal) |
| C2 | Mettre l'enregistrement de nom à jour | Notez le délai avant que les téléphones retrouvent le poste |

### D. Certificat

| № | Essai | Attendu |
| --- | --- | --- |
| D1 | Remplacer le certificat par un certificat **expiré** (si vous en avez un) puis « Vérifier et enregistrer » | Refus : « Certificat expiré… sans repli vers une liaison en clair » |
| D2 | Indiquer un nom que le certificat ne couvre pas | Refus : « Le certificat ne couvre pas le nom… » |
| D3 | Cliquer **Retirer** | « Ouvrir au réseau local » devient indisponible, avec le motif |
| D4 | Renouveler le certificat, remplacer les fichiers, redémarrer le serveur | Les téléphones déjà jumelés se reconnectent sans nouveau jumelage |

### E. Ce qui doit rester impossible

| № | Essai | Attendu |
| --- | --- | --- |
| E1 | Ouvrir `http://regie.mon-eglise.org:48621/` (sans `s`) | Aucune page |
| E2 | Ouvrir `https://<adresse IP du poste>:48621/` | Avertissement du navigateur ou refus ; **ne passez pas outre** |
| E3 | Sans certificat configuré, chercher à ouvrir le réseau local | Case indisponible, motif affiché, rien n'écoute sur le réseau |

## Relevé

| Élément | Valeur |
| --- | --- |
| Date de l'essai | |
| Poste : modèle, système, version de Lyne Studio | |
| Routeur ou point d'accès : modèle | |
| Qui fournit la résolution de nom (hébergeur, routeur, autre) | |
| Autorité de certification, durée de validité | |
| iPhone : modèle, version d'iOS | |
| Android : modèle, version d'Android et de Chrome | |

## Lecture des résultats

- **A et B réussis sur les deux téléphones** : l'option A est viable sur ce réseau. Il reste à écrire les prérequis pour les régies (domaine, certificat, résolution de nom locale, renouvellement).
- **A réussi, B échoué** : l'option A ne tient pas sans Internet sur ce réseau. Soit la régie configure une résolution de nom locale et l'on recommence B, soit on passe à l'option B (client natif) ou C (WebRTC) de la décision.
- **A échoué** : notez l'erreur exacte du téléphone. Les causes les plus probables sont une chaîne de certificats incomplète ou un nom mal résolu.

Transmettez ce relevé : il permettra de clore la décision 0001 et de mettre à jour la [matrice de compatibilité](../compatibilite/matrice.md) avec des essais réels.
