"""Verrous applicatifs PostgreSQL, tenus jusqu'à la fin de la transaction en cours.

Ils ne portent sur aucune ligne : ils ne gênent donc ni les lectures ni les
contrôles de clés étrangères, et ne servent qu'à faire passer l'une après
l'autre des écritures qui ne doivent pas se croiser.
"""
import hashlib

from django.db import connection

CHANGES = 1      # fil des changements d'une organisation
IDEMPOTENCY = 2  # une clé d'idempotence


def hold(namespace: int, name: str) -> None:
    """Attend puis prend le verrou `name` ; il est rendu à la fin de la transaction."""
    if not connection.in_atomic_block:
        raise RuntimeError("Un verrou de transaction n'a de sens que dans une transaction.")
    key = int.from_bytes(hashlib.sha256(name.encode("utf-8")).digest()[:4], "big", signed=True)
    with connection.cursor() as cursor:
        cursor.execute("SELECT pg_advisory_xact_lock(%s, %s)", [namespace, key])


def hold_changes(organization) -> None:
    """Fait passer une à une les écritures au fil des changements d'une organisation.

    Sans cela, deux écritures simultanées pourraient valider leurs numéros dans
    le désordre : un poste qui lit entre les deux avancerait son curseur
    au-delà d'un changement pas encore visible, et ne le recevrait jamais.

    À prendre AVANT de verrouiller un service ou un média, toujours dans cet
    ordre, pour que deux requêtes ne s'attendent jamais l'une l'autre.
    """
    hold(CHANGES, str(organization.pk))
