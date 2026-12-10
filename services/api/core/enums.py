"""Jeux de valeurs nommés pour le contrat OpenAPI (noms stables dans le schéma)."""
from .models import LibraryAsset, Membership, Organization, Show

MEMBERSHIP_STATUS = Membership.Status.choices
MEMBER_ROLE = Membership.Role.choices
ACTIVE_OR_SUSPENDED = Organization.Status.choices
SHOW_STATUS = Show.Status.choices
ASSET_STATUS = LibraryAsset.Status.choices
