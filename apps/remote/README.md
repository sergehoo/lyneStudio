# Lyne Remote — télécommande web mobile

PWA React + TypeScript qui pilote le direct de Lyne Studio depuis un téléphone ou une tablette du **réseau local**, sans cloud. La page est servie par Lyne Studio lui-même ; elle parle le [protocole de contrôle local](../../docs/protocole-controle-local.md) (WebSocket, version 1).

## Ce qu'elle fait

- **Identité de l'appareil** : à son premier jumelage, l'appareil crée une paire de clés ECDSA P-256 par WebCrypto. La clé privée est non exportable et rangée dans IndexedDB ; le poste ne reçoit que la clé publique. Rien de sensible ne va dans `localStorage`, et il n'existe aucun jeton.
- **Jumelage** : en scannant le QR code du poste (secret à usage unique, lu puis retiré de l'adresse) ou en saisissant le code de secours. L'appareil prouve qu'il détient sa clé, puis **attend l'approbation de l'opérateur**, qui lui accorde des capacités.
- **Reconnexion** : l'appareil signe un défi neuf à chaque connexion. Un accès retiré sur le poste ferme la session et détruit la clé.
- **Commandes** : Précédent, Suivant, démarrer, Noir, Sécurité, effacements, média, envoi d'un élément du déroulé (choisir, puis confirmer). Seules les commandes accordées à l'appareil sont affichées, et le poste les contrôle de toute façon.
- **Jamais de faux succès** : « reçue » n'est pas « réussie ». Un bouton ne change d'aspect qu'à réception de l'état confirmé. Sans réponse, le sort de la commande est annoncé comme inconnu ; si la liaison revient à temps, la même commande est représentée et le poste ne l'applique jamais deux fois.
- **Page non sécurisée** : sans HTTPS (hors du poste lui-même), le navigateur ne peut pas créer la clé ; la télécommande l'explique et ne propose aucun mode dégradé.

## Organisation

| Fichier | Rôle |
| --- | --- |
| `src/protocol.ts` | Types du protocole et lecture prudente des messages reçus |
| `src/connection.ts` | Liaison : jumelage, signature du défi, commandes idempotentes, reconnexion (sans React ni navigateur) |
| `src/identity.ts` | Clé d'appareil WebCrypto et son stockage (interface) |
| `src/device.ts` | Clé gardée dans IndexedDB, nom de l'appareil, jumelage porté par le QR code, adresse du poste |
| `src/App.tsx`, `src/components/` | Interface : jumelage, direct, sorties, déroulé |
| `src/i18n.ts` | Textes (français ; anglais prévu) |
| `public/` | Manifeste, service worker, icônes (générées par `tools/make-remote-icons.py`) |
| `e2e/studio.e2e.ts` | Deux parcours de bout en bout contre le vrai serveur : sur ce poste, puis en liaison chiffrée |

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

- `pnpm test` : 33 essais du client du protocole, exécutés directement par Node (transport et horloge factices, vraies clés WebCrypto ; les signatures envoyées sont vérifiées).
- `pnpm build` : vérifie les types puis produit `dist/`. La compilation de Lyne Studio (`cmake --build`) recopie ensuite `dist/` dans l'application, qui le sert sur le port suivant celui du serveur de contrôle (48621 par défaut).
- `pnpm e2e` : lance l'hôte d'essai `lyne-control-testhost` (cible CMake de Lyne Studio) et y fait passer le vrai client. Premier parcours sur ce poste : jumelage approuvé, capacités, commande appliquée une seule fois malgré une coupure, redémarrage du serveur, révocation. Second parcours en WSS avec une autorité de test créée par `openssl` : refus sans autorité reconnue, refus en clair, puis jumelage et commande avec vérification complète. Sans hôte compilé ou sans `openssl`, l'essai concerné est marqué « non essayé ».
- `pnpm dev` : serveur de développement Vite ; la page vise alors le serveur de contrôle du poste sur le port 48620.

## Limites connues

- **Aucun téléphone réel essayé.** La page a été vérifiée dans un navigateur de bureau, sur le poste lui-même (largeur 375 px). Safari sur iOS et Chrome sur Android restent à essayer : [protocole d'essai](../../docs/phase-2/essai-telephones.md).
- **Sur le réseau, HTTPS avec un certificat reconnu est indispensable** (pour la liaison comme pour la création de la clé). Sa faisabilité sur un réseau isolé n'est pas établie : [décision 0001](../../docs/decisions/0001-transport-liaison-locale.md).
- **Installation comme application et service worker** : non vérifiés (le navigateur d'essai refuse les service workers).
- **Effacer les données du navigateur** détruit la clé : l'appareil doit être jumelé de nouveau, et son ancienne entrée révoquée sur le poste.
- **Écran maintenu allumé** : selon le navigateur ; sinon, régler la mise en veille du téléphone.
