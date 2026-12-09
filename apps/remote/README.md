# Lyne Remote — télécommande web mobile

**Pas encore commencé. Prévu en Phase 1.**

PWA React + TypeScript utilisée sur le réseau local, sans cloud : jumelage par QR code avec confirmation sur le poste de régie, puis commandes Précédent, Suivant, Noir, Sécurité, Effacer texte selon le rôle.

Elle parlera le [protocole de contrôle local](../../docs/protocole-controle-local.md), dont le serveur existe déjà dans Lyne Studio (`apps/studio/src/control`). Elle ne pilote jamais directement une sortie matérielle, et n'affiche une commande comme réussie qu'à réception de la confirmation du poste.
