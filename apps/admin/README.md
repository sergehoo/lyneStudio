# Lyne Admin — interface web

Interface React + TypeScript pour gérer une organisation au-dessus de l'[API Lyne Admin](../../services/api/README.md) : membres et rôles, services publiés par les postes, médias, postes Lyne Studio, journal.

**Elle n'intervient jamais dans la projection.** Lyne Studio fonctionne sans elle, sans l'API et sans réseau. Rien ici ne pilote un direct.

État : écrite et vérifiée sur le poste de développement, dans un navigateur de bureau, contre l'API lancée sur ce même poste. **Jamais déployée**, et essayée dans un seul navigateur (voir [Limites](#limites-connues)).

## Ce qu'elle fait

| Rubrique | Ce qu'on y fait | Permission |
| --- | --- | --- |
| Connexion | Session par cookie posé par le serveur ; pas d'inscription publique | — |
| Organisations | Choisir une organisation, en créer une, accepter une invitation | — |
| Services | Liste des services publiés ; déroulé de la révision courante ; **historique** des révisions, chacune relisible | `shows.read` |
| Médias | Liste des médias de l'organisation, dont ceux que les postes déposent avec leurs services ; téléversement avec droits et source déclarés (annonce, envoi à une adresse signée, vérification par le serveur) | `assets.read`, `assets.write` |
| Membres | Inviter, changer de rôle, suspendre ou réactiver, retirer | `members.read`, `members.invite`, `members.manage` |
| Postes | Postes Lyne Studio inscrits, empreinte de leur clé, dernière synchronisation ; **révoquer** | `devices.read`, `devices.revoke` |
| Journal | Qui a fait quoi et quand, par pages | `audit.read` |
| Réglages | Nom, fuseau horaire, langue de l'organisation | `org.settings.read`, `org.settings.write` |

Les services se préparent dans Lyne Studio et se publient depuis le poste : ici, ils se lisent.

## Règles tenues

- **Le serveur décide.** L'interface ne montre que les rubriques que le rôle permet et grise les actions interdites en disant pourquoi ; mais chaque requête est contrôlée par l'API, quoi qu'affiche la page.
- **Rien dans le stockage du navigateur.** La session est un cookie `HttpOnly` que le code de la page ne voit pas ; aucun jeton, aucun mot de passe, aucune donnée n'est gardé dans `localStorage`.
- **Écritures protégées.** Chaque écriture porte le jeton anti-CSRF du serveur ; s'il est périmé, il est renouvelé une fois, pas davantage.
- **Rien n'est écrasé en silence.** Les réglages se modifient à partir de la version lue (`If-Match`) ; si elle a changé entre-temps, le refus du serveur est affiché et rien n'est enregistré.
- **Les refus du serveur sont montrés tels quels**, avec leur motif (dernier propriétaire, contenu différent de l'annonce, connexions trop rapprochées…). Un échec n'est jamais présenté comme un succès.
- **Ce qui ne se rattrape pas demande confirmation** sur place, en disant ce qui va se passer (révoquer un poste, retirer un membre).
- **Aucun contenu inséré comme du HTML** : tout texte venu du serveur est affiché comme du texte.

## Mise en route

Prérequis : Node 23.6 ou plus récent, pnpm, et l'[API installée](../../services/api/README.md).

```bash
cd apps/admin && pnpm install
```

Tout lancer sur ce poste avec des **données de démonstration** (base jetable, comptes fictifs, mot de passe tiré au hasard et écrit dans `build/demo-comptes.txt`) :

```bash
tools/dev-admin.sh --demo
```

Puis ouvrir `http://127.0.0.1:5174`. `--demo` **recrée** la base à chaque lancement. Après un arrêt (fermeture de l'application, redémarrage du poste), `tools/dev-admin.sh --reprise` relance la démonstration telle qu'elle a été laissée : mêmes comptes, même mot de passe, mêmes postes reliés, mêmes médias. Sans `--demo` ni `--reprise`, le script utilise la base de développement telle qu'elle est. Avec `--compilee`, il sert la version compilée (celle qui serait déployée) au lieu du serveur de développement.

Essais du client et des règles d'affichage (17 cas, sans serveur) :

```bash
cd apps/admin && pnpm test
```

Bout en bout contre la vraie API, rôle par rôle (10 parcours ; base jetable, rien ne touche à vos données) :

```bash
tools/admin-e2e.sh
```

Compiler :

```bash
cd apps/admin && pnpm build
```

## Déploiement — non essayé

La compilation produit des fichiers statiques dans `apps/admin/dist/`. Forme recommandée, et la seule essayée (sur ce poste) : **une même origine** pour l'interface et l'API — `/` sert les fichiers statiques, `/api` est relayé vers l'API. Aucun réglage de partage entre origines n'est alors nécessaire.

Si l'interface doit vivre sous un autre nom que l'API : compiler avec `VITE_LYNE_API_BASE=https://api.exemple.org`, déclarer l'origine de l'interface dans `LYNE_ADMIN_ORIGINS` côté API, et garder les deux noms sous le même domaine (le cookie de session est `SameSite=Lax`). **Cette forme n'a pas été essayée.**

À prévoir côté serveur web, non fourni ici : HTTPS, une politique de sécurité de contenu (`default-src 'self'`), et l'interdiction d'affichage dans un cadre.

## Organisation

| Fichier | Rôle |
| --- | --- |
| `src/api.ts` | Client de l'API, indépendant de React et du navigateur : session, anti-CSRF, erreurs, `If-Match`, pagination, téléversement |
| `src/types.ts` | Types du contrat (voir [docs/api/openapi.yaml](../../docs/api/openapi.yaml)) |
| `src/permissions.ts` | Ce que l'interface montre ou grise selon le rôle |
| `src/format.ts`, `src/router.ts`, `src/hooks.ts`, `src/ui.tsx` | Mise en forme, adresses, chargements, composants partagés |
| `src/pages/` | Un fichier par rubrique |
| `src/api.test.ts`, `src/format.test.ts` | Essais sous Node, avec un faux serveur |
| `e2e/admin.e2e.ts` | Le même client contre la vraie API |

## Limites connues

- **Un seul navigateur essayé** : le navigateur intégré de l'outil de développement (moteur Chromium), en largeur de bureau et en largeur de téléphone. Safari, Firefox et les navigateurs mobiles n'ont pas été essayés.
- **Jamais déployée** : ni HTTPS réel, ni serveur web de production, ni la forme « deux origines ».
- **Lecture seule pour les services** : on ne crée ni ne modifie un déroulé ici.
- **Médias** : pas d'aperçu, pas de téléchargement, pas de suppression ; téléversement limité à 256 Mo depuis le navigateur (le fichier y est lu en entier pour calculer son empreinte). Un fichier ajouté depuis cette interface n'est cité par aucun service : il n'est pas distribué aux postes, qui ne reprennent que les médias de leurs services.
- **Compte** : pas de changement de mot de passe ni de création de compte depuis l'interface (l'API ne les propose pas) ; les invitations ne sont pas envoyées par e-mail.
- **Postes** : l'inscription se fait depuis Lyne Studio ; ici on consulte et on révoque.
- **Français seulement** : les textes sont dans les écrans, pas encore regroupés pour une traduction.
- **Accessibilité** : libellés, rôles et repères de focus de base ; aucun audit n'a été fait.
- **Affichage étroit** : utilisable (les tableaux défilent horizontalement), mais pensé d'abord pour un écran de bureau.
