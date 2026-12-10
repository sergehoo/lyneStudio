# Lyne Remote — télécommande web mobile

PWA React + TypeScript qui pilote le direct de Lyne Studio depuis un téléphone ou une tablette du **réseau local**, sans cloud ni Internet. La page est servie par Lyne Studio lui-même ; elle parle le [protocole de contrôle local](../../docs/protocole-controle-local.md) (WebSocket, version 1).

## Ce qu'elle fait

- **Jumelage** : en scannant le QR code affiché par la régie (fenêtre « Télécommande ») ou en saisissant le code à six chiffres. Le bon code ne suffit pas : l'opérateur **confirme l'appareil sur le poste** et lui donne un rôle.
- **Rôles** : Régisseur (toutes les commandes), Assistant (Précédent et Suivant), Lecture seule. Les commandes interdites au rôle ne sont pas affichées, et le poste les refuserait de toute façon.
- **Commandes** : Précédent, Suivant, démarrer le service, Noir, Sécurité, Effacer texte, Effacer média, Effacer tout, lecture/pause/arrêt du média à l'antenne, envoi d'un élément du déroulé à l'antenne (en deux temps : choisir, puis confirmer).
- **Jamais de faux succès** : un bouton ne change d'aspect qu'à réception de l'état confirmé par le poste. Sans réponse en 4 s, liaison coupée ou refus du poste : l'échec est affiché avec son motif.
- **Reprise** : le jeton de session reste sur l'appareil ; après une coupure, la liaison reprend seule. Si la régie a redémarré ou retiré l'appareil, le code est redemandé.

## Organisation

| Fichier | Rôle |
| --- | --- |
| `src/protocol.ts` | Types du protocole et lecture prudente des messages reçus |
| `src/connection.ts` | Liaison : jumelage, jeton, commandes, délais, reconnexion (sans React ni navigateur) |
| `src/device.ts` | Stockage local, nom de l'appareil, code porté par le QR code, adresse du poste |
| `src/App.tsx`, `src/components/` | Interface : jumelage, direct, sorties, déroulé |
| `src/i18n.ts` | Textes (français ; anglais prévu) |
| `public/` | Manifeste, service worker, icônes (générées par `tools/make-remote-icons.py`) |
| `e2e/studio.e2e.ts` | Essai de bout en bout contre le vrai serveur de contrôle |

## Commandes

Prérequis : Node ≥ 23.6 et pnpm.

```bash
pnpm install
```

```bash
pnpm test
```

```bash
pnpm build
```

```bash
pnpm e2e
```

- `pnpm test` : 26 essais du client de protocole, exécutés directement par Node (socket et horloge factices, aucune dépendance).
- `pnpm build` : produit `dist/`. La compilation de Lyne Studio (`cmake --build`) recopie ensuite `dist/` dans l'application, qui le sert sur le port suivant celui du serveur de contrôle (48621 par défaut).
- `pnpm e2e` : lance l'hôte d'essai `lyne-control-testhost` (cible CMake de Lyne Studio) et y fait passer le vrai client : jumelage confirmé, rôles, commandes, révocation, coupure. Sans hôte compilé, l'essai est marqué « non essayé ».
- `pnpm dev` : serveur de développement Vite ; la page vise alors le serveur de contrôle du poste sur le port 48620.

## Limites connues

- **Liaison non chiffrée** (HTTP et WebSocket simples) : à réserver au réseau de la régie. Le code de jumelage à usage unique, la confirmation sur le poste et la révocation limitent le risque, sans remplacer le chiffrement.
- **Installation comme application** : les navigateurs n'autorisent le service worker et l'installation complète que sur une page sécurisée (HTTPS ou le poste lui-même). Sur le réseau local en HTTP, Lyne Remote s'utilise comme une page web, avec au mieux un raccourci sur l'écran d'accueil. Le service worker n'a pas pu être essayé (le navigateur d'essai le refuse).
- **Écran maintenu allumé** : même contrainte de page sécurisée ; sinon, régler la mise en veille du téléphone.
- **Vérification de types** : `pnpm typecheck` (tout le projet) demande les paquets `@types/react`, `@types/react-dom` et `@types/node`, qui ne sont pas installés. `pnpm typecheck:core` vérifie en mode strict les modules sans React (`protocol`, `connection`, `device`, `i18n`) ; les fichiers `.tsx` et les essais ne sont pas encore vérifiés par le compilateur.
- **Appareils réels** : essayée dans un navigateur de bureau en largeur mobile (375 px) sur la boucle locale ; aucun téléphone ni tablette réels n'a été essayé.
