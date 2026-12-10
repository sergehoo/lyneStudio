# API Lyne Admin

Service Python — **Django 5.2 LTS, Django REST Framework, PostgreSQL** — qui porte les comptes, les organisations, les membres, les services et leurs révisions, les médias, les postes Lyne Studio inscrits, la synchronisation et l'audit. Étape 2.4 de la [préparation technique de la Phase 2](../../docs/phase-2/preparation-technique.md).

**Cette API ne pilote jamais le direct.** Aucune commande de régie (suivant, noir, sécurité…) n'y existe : elles restent sur l'[API locale de Lyne Studio](../../docs/protocole-controle-local.md). L'API n'est pas requise pour projeter.

Contrat complet, généré depuis le code : [docs/api/openapi.yaml](../../docs/api/openapi.yaml).

## Ce qui est livré

| Domaine | Points d'entrée (sous `/api/v1/`) |
| --- | --- |
| Session | `GET auth/csrf`, `POST auth/login`, `POST auth/logout`, `GET me` |
| Organisations | `GET, POST organizations` · `GET, PATCH organizations/{org_id}` |
| Membres | `GET, POST organizations/{org_id}/members` · `PATCH, DELETE …/members/{member_id}` · `POST invitations/{id}/accept` |
| Services | `GET, POST …/shows` · `GET …/shows/{show_id}` · `GET, POST …/shows/{show_id}/revisions` · `GET …/shows/{show_id}/revisions/{numéro}` |
| Médias | `GET …/assets` · `POST …/assets/uploads` · `PUT uploads/{id}?signature=…` · `POST …/assets/{asset_id}/complete` |
| Synchronisation | `GET …/sync/changes?cursor=` · `POST …/sync/operations` · `POST …/sync/assets` · `GET …/sync/assets/{id}` · `POST …/sync/assets/{id}/complete` · `GET …/sync/assets/{id}/content` (requêtes signées par le poste) |
| Postes | `GET, POST …/installations` · `DELETE …/installations/{id}` |
| Audit | `GET …/audit?cursor=` |
| Contrat | `GET schema` (OpenAPI 3) |

Ajouts par rapport au tableau de la préparation technique, nécessaires pour que les parcours soient complets : la session (`auth/*`), l'acceptation d'une invitation, l'inscription d'un poste (`POST installations`) et la cible du téléversement (`PUT uploads/{id}`).

## Règles tenues

- **Cloisonnement.** Toute requête passe par l'appartenance *active* du demandeur à l'organisation de l'adresse. Une organisation étrangère répond 404, exactement comme une organisation qui n'existe pas. Un identifiant d'organisation placé dans le corps n'accorde rien. Changer un identifiant à la main dans l'adresse ne donne accès à rien.
- **Rôles et permissions nommées.** `owner`, `admin`, `editor`, `operator`, `viewer` ; le contrôle se fait sur des permissions (`shows.write`, `members.invite`, `devices.revoke`, `audit.read`…), jamais sur le nom du rôle. Une organisation garde toujours un propriétaire actif.
- **Révisions immuables.** Modifier un service crée une révision rattachée à sa révision parente. Un déclencheur PostgreSQL refuse toute modification ou suppression d'une révision, quel que soit le code qui écrit.
- **Concurrence explicite.** `ETag` à la lecture, `If-Match` et `base_revision` à l'écriture. Si la base n'est plus courante : `409 revision_conflict`, avec la révision courante ; rien n'est écrasé ni enregistré à moitié.
- **Idempotence.** `Idempotency-Key` est obligatoire pour publier une révision, finaliser un média et envoyer un lot de synchronisation : une requête rejouée reçoit la réponse d'origine ; la même clé pour une autre requête est refusée. Chaque opération de synchronisation porte en plus son propre identifiant stable.
- **Synchronisation hors ligne d'abord.** Le poste rejoue sa file ; le serveur répond pour chaque opération `applied`, `duplicate`, `conflict` ou `rejected`. Un lot qui contient un conflit répond 409 et détaille chaque opération ; les autres opérations du lot sont traitées normalement. Une opération en conflit ou rejetée est close : représentée telle quelle, elle reçoit la même issue (et de nouveau un 409 pour un conflit) ; après fusion, le poste publie une **nouvelle** opération au-dessus de la révision courante. L'identifiant d'une opération est propre à l'organisation.
- **Fil des changements sans trou.** Les écritures d'une même organisation passent une à une (verrou applicatif PostgreSQL) : un poste qui suit le fil par curseur ne peut pas sauter un changement validé en retard.
- **Postes authentifiés par leur clé.** Chaque requête de synchronisation est signée (ECDSA P-256) par la clé privée du poste, dont le serveur ne connaît que la clé publique. Méthode, chemin, corps, date et aléa sont signés : une requête ne peut être ni altérée, ni rejouée, ni présentée plus de cinq minutes après. La vérification est confiée à la bibliothèque `cryptography`.
- **Empreinte recalculée.** Le serveur recalcule l'empreinte SHA-256 de chaque manifeste sur sa forme canonique (clés triées, sans espace, UTF-8) et rejette une opération dont l'empreinte annoncée diffère. Les clients doivent donc écrire le JSON de la même façon : des vecteurs partagés ([docs/api/canonical-json-vectors.json](../../docs/api/canonical-json-vectors.json)) sont contrôlés par les essais du serveur et de Lyne Studio. Un manifeste contenant un caractère nul ou un demi-caractère est refusé (400).
- **Médias des postes.** Un poste annonce un média sous l'identifiant qu'il porte dans sa bibliothèque — celui que citent les services. Le serveur répond qu'il a déjà ce contenu, ou donne une adresse de dépôt temporaire ; après vérification, les autres postes de l'organisation peuvent en lire la fiche et le contenu, en flux. **Un média disponible ne change plus** : la même fiche annoncée avec un autre contenu est refusée (`409 asset_content_differs`). Un dépôt inachevé peut être repris à neuf.
- **Médias.** Annonce (taille, type, SHA-256, droits déclarés), adresse de téléversement temporaire et signée, contenu lu en flux sans dépasser la taille annoncée, puis vérification de la taille et de l'empreinte. Un contenu qui diffère de l'annonce est supprimé.
- **Audit en ajout seul**, garanti par un déclencheur PostgreSQL, aux métadonnées minimales : jamais de mot de passe, de clé, de signature ni de contenu de service.
- **Erreurs** au format `application/problem+json` (`type`, `title`, `status`, `detail`, `instance`, `code` stable).
- **Session web** par cookie `Secure`, `HttpOnly`, `SameSite=Lax`, avec protection anti-CSRF (jeton et contrôle de l'origine) ; aucun jeton n'est renvoyé au client. HTTPS exigé ; essais de connexion limités à 10 par minute. CORS limité aux origines déclarées, sans joker.

## Mise en route (développement)

Prérequis : Python 3.12, [uv](https://docs.astral.sh/uv/), PostgreSQL 16.

```bash
cd services/api && uv venv --python 3.12 .venv && uv pip install --python .venv/bin/python -r requirements.lock
```

Base de développement privée au dépôt (dossier `build/pg/`, aucune écoute réseau, aucun service installé) :

```bash
tools/dev-postgres.sh start
```

```bash
cd services/api && LYNE_DEBUG=1 .venv/bin/python manage.py migrate
```

Essais (77 cas, sur PostgreSQL, dont quatre avec de vraies transactions simultanées) :

```bash
cd services/api && LYNE_ALLOW_DEV_KEY=1 .venv/bin/python manage.py test core
```

Créer un compte (il n'existe pas d'inscription publique ; le mot de passe est demandé au clavier, ou lu dans une variable d'environnement avec `--password-env NOM` pour un script d'essai) :

```bash
cd services/api && LYNE_DEBUG=1 .venv/bin/python manage.py create_account vous@exemple.org --name "Votre nom"
```

Serveur de développement, sur ce poste uniquement :

```bash
cd services/api && LYNE_DEBUG=1 .venv/bin/python manage.py runserver 127.0.0.1:8000
```

Données de démonstration (organisation fictive, un compte par rôle, services au contenu original, postes, média) — **refusées hors développement** ; le mot de passe commun est lu dans une variable d'environnement. Le plus simple est de passer par `tools/dev-admin.sh --demo`, qui prépare une base jetable et lance l'interface :

```bash
tools/dev-admin.sh --demo
```

Regénérer le contrat OpenAPI après une modification :

```bash
cd services/api && LYNE_ALLOW_DEV_KEY=1 .venv/bin/python manage.py spectacular --validate --file ../../docs/api/openapi.yaml
```

Arrêter la base de développement :

```bash
tools/dev-postgres.sh stop
```

## Réglages

Sans variable, les réglages sont ceux de la production : HTTPS exigé, cookies sécurisés, aucun hôte accepté.

| Variable | Rôle |
| --- | --- |
| `LYNE_SECRET_KEY` | Clé secrète de Django. **Obligatoire hors développement** ; jamais dans le dépôt |
| `LYNE_DEBUG=1` | Mode développement : HTTP permis, hôtes locaux acceptés, clé de développement tirée au hasard dans `build/` |
| `LYNE_ALLOWED_HOSTS` | Noms d'hôte servis, séparés par des virgules |
| `LYNE_ADMIN_ORIGINS` | Origines de Lyne Admin autorisées (CORS et anti-CSRF), séparées par des virgules |
| `LYNE_DB_NAME`, `LYNE_DB_USER`, `LYNE_DB_PASSWORD`, `LYNE_DB_HOST`, `LYNE_DB_PORT` | Base PostgreSQL |
| `LYNE_BEHIND_PROXY=1` | Fait confiance à `X-Forwarded-Proto` du mandataire TLS |
| `LYNE_MEDIA_ROOT` | Dossier des médias (stockage local) |
| `LYNE_UPLOAD_MAX_BYTES` | Taille maximale d'un média (2 Gio par défaut) |

Hors médias, un corps de requête de plus de 4 Mio est refusé (`413 request_too_large`) avant d'être lu ; un manifeste de service est limité à 1 Mio et un lot de synchronisation à 50 opérations.

## Organisation

| Fichier | Rôle |
| --- | --- |
| `core/models.py` | Modèle de données |
| `core/migrations/0002_immutability_triggers.py` | Déclencheurs PostgreSQL : révisions immuables, audit en ajout seul |
| `core/permissions.py` | Rôles, permissions nommées, accès par appartenance |
| `core/views.py`, `core/sync.py` | Points d'entrée |
| `core/installation_auth.py`, `core/signatures.py` | Requêtes signées des postes |
| `core/idempotency.py`, `core/locks.py`, `core/problems.py`, `core/audit.py`, `core/storage.py` | Idempotence, verrous, erreurs, audit, stockage des médias |
| `core/tests/` | Essais, dont le cloisonnement entre organisations |

## Limites connues

- **Jamais déployée.** Vérifiée par ses essais sur le PostgreSQL 16.13 du poste de développement. Aucun hébergement, aucun certificat, aucun mandataire TLS n'ont été essayés.
- **Interface Lyne Admin** : elle existe ([apps/admin](../../apps/admin/README.md)) et a été vérifiée contre cette API sur ce poste ; elle n'a jamais été déployée.
- **Synchronisation essayée sur ce poste seulement.** Le client de Lyne Studio existe ([docs/synchronisation.md](../../docs/synchronisation.md)) et `tools/sync-e2e.sh` le fait tourner contre cette API, lancée par le serveur de développement de Django sur `127.0.0.1`. Aucun essai contre un serveur hébergé.
- **Médias** : stockage sur disque local seulement (le stockage objet compatible S3 est prévu derrière la même interface) ; le type de contenu n'est contrôlé que par l'en-tête annoncé, sans inspection du fichier ; pas de reprise d'un transfert interrompu ni de lecture partielle ; aucun média n'est jamais supprimé ; pas de dédoublonnage par contenu ; les membres ne peuvent pas télécharger un média depuis l'interface.
- **Invitations sans e-mail** : aucune messagerie n'est branchée. La personne invitée voit l'invitation dans `GET /me` une fois connectée.
- **Identité** : comptes Django locaux. Le choix d'un fournisseur d'identité (OIDC) reste ouvert et ne change pas le protocole local.
- **Non décidés** : limites de stockage, durée de conservation de l'audit, suppression d'une organisation (aucun point d'entrée ne supprime une organisation, un service ou une révision).
- **Limitation de débit** : seule la connexion est limitée, avec le cache en mémoire de Django (par processus).
- **Signature des postes** : le nom du serveur n'entre pas dans le message signé. Un poste inscrit avec la même clé sur deux serveurs (essai et production, par exemple) devrait utiliser deux clés.
- **Charge** : les essais d'accès simultanés portent sur quelques postes ; aucune mesure de charge n'a été faite. Les écritures d'une organisation étant traitées une à une, le débit d'écriture par organisation est volontairement limité.
