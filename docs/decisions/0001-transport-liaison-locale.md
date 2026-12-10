# Décision 0001 — Transport de la liaison locale des télécommandes

| | |
| --- | --- |
| **État** | **En attente** — la décision ne peut être prise qu'après les essais sur téléphones réels ([protocole d'essai](../phase-2/essai-telephones.md)) |
| **Date** | 10 décembre 2026 |
| **Décideur** | Le propriétaire du projet |
| **Référence** | [Préparation technique de la Phase 2](../phase-2/preparation-technique.md), sections 1, 2, 3.1 et 7 (étape 2.1) |

Ce document dit ce qui est construit, ce qui est prouvé, ce qui ne l'est pas, et ce qu'il reste à trancher. Il ne déclare pas la liaison locale « chiffrée et utilisable sur téléphone » : rien ne permet encore de l'affirmer.

## Contexte

En fin de Phase 1, la télécommande parlait au poste en clair (`ws://`, `http://`). La préparation technique impose :

- aucun canal de contrôle en clair sur le réseau, vérification TLS complète ;
- **pas** de certificat auto-signé accompagné d'une consigne « ignorer l'avertissement », **pas** de repli silencieux vers `ws://` ;
- un protocole de commandes indépendant du transport, pour pouvoir changer de couche si WSS ne tient pas sur un réseau local isolé.

Deux contraintes de la plateforme web pèsent sur le choix (sources citées dans la préparation technique) :

1. une page servie en HTTPS ne peut pas ouvrir une liaison WebSocket non chiffrée ;
2. le code d'une page ne peut pas faire accepter au navigateur un certificat qu'il juge invalide.

Par ailleurs, la clé d'appareil exigée pour l'authentification (WebCrypto) n'existe que sur une page sécurisée. **Sans HTTPS valide, la télécommande web ne peut donc pas fonctionner du tout sur le réseau** : ce n'est pas seulement une question de confidentialité.

## Ce qui est construit

| Élément | Réalisation |
| --- | --- |
| Séparation transport / protocole | Côté télécommande, le protocole (`connection.ts`) reçoit son transport par une interface (`Transport`, `TransportFactory`) ; `webSocketTransport` n'en est qu'une implémentation. Côté poste, le protocole ne dépend pas du mode d'écoute. |
| Mode « ce poste » | Boucle locale uniquement (`127.0.0.1`), en clair : rien ne circule sur le réseau. Sert au navigateur du poste et aux essais. |
| Mode « réseau local » | WSS (contrôle) et HTTPS (page), TLS 1.2 au minimum, suites à confidentialité persistante et chiffrement authentifié. |
| Identité TLS du poste | Certificat et clé **fournis par l'organisation**, pour un nom DNS. Refusés : certificat auto-signé ou auto-émis, expiré, pas encore valable, nom non couvert, clé chiffrée ou d'un autre type. |
| Essai réel avant ouverture | Au moment de configurer puis de démarrer, le poste se connecte à lui-même avec la vérification complète d'un client (chaîne, nom, dates). Échec : le réseau local reste fermé. |
| Absence de repli | Sans identité valide, « Ouvrir au réseau local » est indisponible et l'interface en donne la raison. Aucun chemin de code n'ouvre le réseau en clair. |
| Contrôles d'accès | En-têtes `Origin` et `Host` vérifiés, politique de contenu limitée au serveur de contrôle du poste, limites de débit par adresse. |
| Authentification applicative | Indépendante de TLS : clé d'appareil, défi signé, approbation de l'opérateur (voir le [protocole](../protocole-controle-local.md)). |

## Ce qui est prouvé

Sur le poste de développement (macOS 27.2.1, Qt 6.12.1 avec OpenSSL 4.1.1, Node 25.9), avec une **autorité de certification de test** fabriquée à la volée par `openssl` :

| Vérification | Résultat |
| --- | --- |
| Client Qt qui connaît l'autorité et demande le bon nom | Liaison chiffrée établie (TLS 1.2 ou 1.3) |
| Client qui ne connaît que les autorités du système | Poignée de main refusée, aucun message échangé |
| Bon certificat, autre nom demandé | Refusé |
| Client en clair sur le port chiffré | Aucune réponse |
| Clé qui ne correspond pas au certificat | Détectée par l'essai réel de poignée de main, dont dépendent la configuration et le démarrage |
| Client de Lyne Remote (Node) en WSS, vérification complète | Jumelage approuvé puis commande appliquée |
| Page servie en HTTPS, en-tête `Host` inattendu | Refusée (421), même sur une liaison chiffrée valide |
| Retrait du certificat | Réseau local de nouveau indisponible ; le mode « ce poste » reste utilisable |

Aucun de ces essais ne désactive un contrôle : le client de test fait confiance à l'autorité de test de façon explicite, comme un téléphone ferait confiance d'office à une autorité publique.

## Ce qui n'est PAS prouvé

- **Aucun téléphone réel.** Ni Safari sur iOS, ni Chrome sur Android n'ont ouvert la page.
- **Aucun certificat d'une autorité publique.** Tous les essais reposent sur une autorité de test que les téléphones ne connaissent pas.
- **La résolution du nom sur le réseau de la régie**, avec et sans accès Internet.
- **Le changement d'adresse du poste**, l'expiration et le renouvellement du certificat en conditions réelles.
- **L'installation comme application et le service worker** sur un vrai téléphone (le navigateur d'essai du poste les refuse).

L'essai de Phase 1 dans le navigateur intégré, comme celui de cette phase, n'établit rien sur ces points.

## Le point dur : un nom, un certificat, un réseau isolé

Ce paragraphe est une analyse, pas un résultat d'essai.

Une autorité publique ne certifie qu'un **nom DNS public** que l'organisation contrôle ; elle ne certifie ni une adresse IP privée ni un nom en `.local`. Le téléphone doit donc résoudre ce nom public vers l'adresse **privée** du poste. Trois difficultés en découlent, à vérifier une par une :

1. **Sans Internet**, le téléphone ne peut interroger aucun serveur de noms public. Il faut qu'un serveur de noms du réseau local (souvent le routeur) réponde pour ce nom, ou que la réponse soit encore en mémoire. Beaucoup de régies n'ont pas la main sur ce réglage.
2. **Si l'adresse du poste change** (bail DHCP), l'enregistrement de nom devient faux. Il faut une adresse réservée ou une mise à jour de l'enregistrement.
3. **Le renouvellement du certificat** (typiquement tous les 90 jours chez les autorités gratuites) demande un accès Internet périodique et une preuve de contrôle du nom, à faire par une machine de l'organisation. Un certificat expiré ferme la liaison (le poste le refuse), sans repli.

Certains routeurs filtrent en outre les réponses de noms publics qui pointent vers une adresse privée. C'est à constater sur le réseau réel.

## Options

| | Option | Ce qu'elle exige | Inconnues |
| --- | --- | --- | --- |
| **A** | **WSS/HTTPS avec certificat reconnu** (construite) | Un nom de domaine, un certificat renouvelé, une résolution de nom qui fonctionne sur le réseau de la régie | Les trois difficultés ci-dessus ; comportement réel des navigateurs mobiles |
| **B** | **Client natif** (application iOS/Android) qui épingle la clé du poste | Développement et diffusion de deux applications ; le protocole de commandes est réutilisé tel quel | Coût, délais des magasins d'applications ; plus de dépendance au DNS ni à une autorité |
| **C** | **WebRTC DataChannel**, établissement par QR codes | Une page servie depuis une origine HTTPS (publique, puis mise en cache), un échange de signaux authentifié dans les deux sens | Faisabilité sans Internet après la première visite ; retour du signal du téléphone vers le poste ; comportement sur réseaux d'entreprise |

Dans les trois cas, le protocole de commandes, le jumelage par clé d'appareil et les capacités restent ceux de la version 2 : seul le transport change.

## Avis de l'auteur du code (à confirmer ou infirmer par les essais)

- L'option A est la seule réalisable sans développement supplémentaire, et elle convient à une régie qui dispose d'un domaine, d'un accès Internet au moins occasionnel et d'un réseau qu'elle administre.
- Elle risque d'être **impraticable sur un réseau réellement isolé** ou non administré, pour la raison de résolution de nom exposée plus haut. Si les essais le confirment, l'option B est la plus sûre techniquement (aucune dépendance extérieure le jour du culte), au prix de deux applications à maintenir.
- L'option C ne devrait être étudiée que si B est écartée pour des raisons de coût ou de diffusion.

## Ce qu'il faut pour trancher

1. Dérouler le [protocole d'essai sur téléphones](../phase-2/essai-telephones.md) avec un vrai nom de domaine et un certificat d'une autorité publique.
2. Reporter les résultats dans son tableau.
3. Décider : A retenue telle quelle, A retenue avec des prérequis écrits pour les régies, ou passage à B (ou C).

D'ici là, l'état livré est le suivant : **la télécommande fonctionne sur le poste lui-même ; sur le réseau, elle est indisponible tant qu'un certificat valide n'est pas configuré, et l'interface le dit.**

## Écarts connus par rapport à la préparation technique

- **Clé privée TLS** : lue dans le fichier fourni par l'organisation, dont seul le chemin est enregistré. Elle n'est pas encore importée dans le Trousseau macOS (ni DPAPI sous Windows). Le poste avertit si le fichier est lisible par d'autres comptes.
- **Vérification des signatures d'appareils** : confiée à Security.framework sur macOS. Sur les autres plateformes, aucune implémentation n'existe encore ; la télécommande y est fermée plutôt que mal protégée.
- **Purge du journal de contrôle** : le journal est en ajout seul, sans purge configurable pour l'instant.
- **Confirmation sur le poste pour les commandes majeures** (arrêt d'un direct, audio) : sans objet tant que ces commandes n'existent pas.
