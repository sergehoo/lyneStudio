# 0003 — Lyne Broadcast : une clé propre à la régie, épinglée par l'application

**Date** : 16 décembre 2026. **État** : appliquée.

## Contexte

La décision 0001 refuse, pour la télécommande dans un navigateur, un certificat auto-signé accompagné d'une consigne
« ignorer l'avertissement » : un navigateur ne peut pas épingler une clé. Elle cite l'option B : un **client natif** qui
épingle la clé du poste. Lyne Broadcast (`apps/broadcast`) est un tel client natif.

## Décision

- Pour Lyne Broadcast seulement, la régie a **sa propre clé** (RSA 2048), créée au premier usage par l'`openssl` du système
  et gardée avec la bibliothèque (`broadcast-tls/`, clé lisible par l'utilisateur seul). Elle ne sert pas aux télécommandes
  Lyne Remote, dont les règles (décision 0001) ne changent pas.
- Le **QR d'appairage**, scanné dans la salle, porte l'empreinte SHA-256 de cette clé ; l'application refuse toute autre
  clé. Aucune liaison en clair, aucune consigne d'ignorer un avertissement.
- Le QR ne porte qu'un jeton à usage unique (10 minutes) ; chaque téléphone reçoit ensuite ses propres accès, que la régie
  peut retirer.
- La passerelle vidéo (MediaMTX) sert le WHIP en https **avec la même clé** : le téléphone y vérifie la même empreinte, et
  refuse une adresse en http. Sans clé, la passerelle ne démarre pas.

## Conséquences

- Pas de nom de domaine ni de certificat à fournir pour appairer un téléphone sur le réseau local.
- Changer la clé (dossier `broadcast-tls/` effacé) oblige à réappairer les téléphones.
- Mode Internet (plus tard) : passerelle derrière un certificat public, en plus de l'épinglage de la régie.
