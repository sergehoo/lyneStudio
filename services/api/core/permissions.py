"""Rôles d'organisation, permissions nommées et accès aux organisations.

Le contrôle fin découle de permissions nommées, pas du rôle lui-même. Un
identifiant d'organisation reçu du client n'accorde jamais d'accès : il est
toujours confronté aux appartenances actives du demandeur. Une organisation
à laquelle on n'appartient pas répond comme si elle n'existait pas.
"""
from django.db.models import QuerySet

from .models import Membership, Organization, User
from .problems import Problem

READ_CONTENT = {"shows.read", "assets.read"}

ROLE_PERMISSIONS: dict[str, frozenset[str]] = {
    Membership.Role.VIEWER: frozenset(READ_CONTENT | {"org.settings.read"}),
    Membership.Role.OPERATOR: frozenset(READ_CONTENT | {"org.settings.read", "devices.read"}),
    Membership.Role.EDITOR: frozenset(READ_CONTENT | {"org.settings.read", "members.read", "shows.write", "assets.write", "devices.read"}),
    Membership.Role.ADMIN: frozenset(
        READ_CONTENT
        | {
            "org.settings.read", "org.settings.write", "members.read", "members.invite", "members.manage",
            "shows.write", "assets.write", "devices.read", "devices.enroll", "devices.revoke", "audit.read",
        }
    ),
}
# Le propriétaire a tout ce qu'a l'administrateur, plus la gestion des propriétaires.
ROLE_PERMISSIONS[Membership.Role.OWNER] = frozenset(ROLE_PERMISSIONS[Membership.Role.ADMIN] | {"owners.manage"})

ALL_PERMISSIONS = sorted(ROLE_PERMISSIONS[Membership.Role.OWNER])


def permissions_of(role: str) -> frozenset[str]:
    return ROLE_PERMISSIONS.get(role, frozenset())


def organizations_of(user: User) -> QuerySet[Organization]:
    """Organisations où ce compte est membre actif."""
    return Organization.objects.filter(
        memberships__user=user, memberships__status=Membership.Status.ACTIVE, status=Organization.Status.ACTIVE
    ).distinct()


def membership_or_404(user: User, org_id) -> Membership:
    """Appartenance active du demandeur, ou 404 — sans révéler si l'organisation existe."""
    membership = (
        Membership.objects.select_related("organization")
        .filter(user=user, organization_id=org_id, status=Membership.Status.ACTIVE, organization__status=Organization.Status.ACTIVE)
        .first()
    )
    if membership is None:
        raise Problem(404, "not_found", "Ressource introuvable", "Cette organisation n'existe pas ou ne vous est pas accessible.")
    return membership


def require(membership: Membership, permission: str) -> None:
    if permission not in permissions_of(membership.role):
        raise Problem(
            403, "permission_denied", "Permission insuffisante",
            f"Votre rôle dans cette organisation ne donne pas la permission « {permission} ».", required_permission=permission,
        )


def access(user: User, org_id, permission: str) -> Membership:
    membership = membership_or_404(user, org_id)
    require(membership, permission)
    return membership
