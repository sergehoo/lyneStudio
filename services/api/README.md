# API Lyne — comptes, contenus, synchronisation

**Pas encore commencé. Prévu en Phase 2.**

Service Python, Django 5.2 LTS et Django REST Framework, sur PostgreSQL, avec stockage objet compatible S3 pour les médias cloud. Il porte les organisations, utilisateurs, rôles, bibliothèques et la synchronisation avec les postes de régie.

Contraintes fixées par le cahier des charges :

- jamais requis pour avancer une diapositive ;
- synchronisation avec gestion explicite des conflits, sans écraser en silence une modification locale ;
- clés de synchronisation stables et actions réseau idempotentes ;
- séparation des données d'organisation, des permissions, des clés et des données d'audience.

À vérifier au démarrage : la version de Python (le poste de développement a Python 3.14 ; confirmer qu'elle est prise en charge par la version de Django 5.2 retenue).
