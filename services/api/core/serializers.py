"""Formes d'entrée et de sortie de l'API v1."""
import re
import zoneinfo

from rest_framework import serializers

from .models import AuditEvent, LibraryAsset, Membership, Organization, Show, ShowRevision, StudioInstallation, User, canonical_json
from .permissions import permissions_of

MANIFEST_MAX_BYTES = 1024 * 1024
SHA256 = re.compile(r"^[0-9a-f]{64}$")
ASSET_KINDS = ("image", "video", "audio", "other")
RIGHTS = ("owned", "licensed", "public-domain", "unknown")


# --- Comptes ----------------------------------------------------------------------


class LoginSerializer(serializers.Serializer):
    email = serializers.EmailField()
    password = serializers.CharField(write_only=True, trim_whitespace=False, max_length=256)


class UserSerializer(serializers.ModelSerializer):
    class Meta:
        model = User
        fields = ["id", "email", "display_name", "locale"]
        read_only_fields = fields


class MembershipSummarySerializer(serializers.ModelSerializer):
    """Une organisation du compte connecté, avec son rôle et ses permissions."""

    organization_id = serializers.UUIDField(source="organization.id")
    name = serializers.CharField(source="organization.name")
    slug = serializers.CharField(source="organization.slug")
    permissions = serializers.SerializerMethodField()

    class Meta:
        model = Membership
        fields = ["id", "organization_id", "name", "slug", "role", "status", "permissions"]

    def get_permissions(self, membership) -> list[str]:
        return sorted(permissions_of(membership.role)) if membership.status == Membership.Status.ACTIVE else []


class MeSerializer(serializers.Serializer):
    user = UserSerializer()
    organizations = MembershipSummarySerializer(many=True)
    invitations = MembershipSummarySerializer(many=True)


# --- Organisations ------------------------------------------------------------------


def _valid_timezone(value: str) -> str:
    if value not in zoneinfo.available_timezones():
        raise serializers.ValidationError("Fuseau horaire inconnu.")
    return value


class OrganizationSerializer(serializers.ModelSerializer):
    timezone = serializers.CharField(max_length=64, validators=[_valid_timezone], required=False)

    class Meta:
        model = Organization
        fields = ["id", "name", "slug", "timezone", "language", "settings", "status", "created_at", "updated_at"]
        read_only_fields = ["id", "status", "created_at", "updated_at"]

    def validate_settings(self, value):
        if not isinstance(value, dict):
            raise serializers.ValidationError("Un objet est attendu.")
        return value


class OrganizationUpdateSerializer(OrganizationSerializer):
    class Meta(OrganizationSerializer.Meta):
        read_only_fields = ["id", "slug", "status", "created_at", "updated_at"]


# --- Membres --------------------------------------------------------------------------


class MemberSerializer(serializers.ModelSerializer):
    email = serializers.SerializerMethodField()
    display_name = serializers.SerializerMethodField()

    class Meta:
        model = Membership
        fields = ["id", "email", "display_name", "role", "status", "invited_at", "joined_at"]
        read_only_fields = fields


    def get_email(self, membership) -> str:
        return membership.user.email if membership.user_id else membership.invited_email

    def get_display_name(self, membership) -> str:
        return membership.user.display_name if membership.user_id else ""


class InviteSerializer(serializers.Serializer):
    email = serializers.EmailField()
    role = serializers.ChoiceField(choices=Membership.Role.choices)


class MemberUpdateSerializer(serializers.Serializer):
    role = serializers.ChoiceField(choices=Membership.Role.choices, required=False)
    status = serializers.ChoiceField(choices=[Membership.Status.ACTIVE, Membership.Status.SUSPENDED], required=False)

    def validate(self, attrs):
        if not attrs:
            raise serializers.ValidationError("Indiquez un rôle ou un état.")
        return attrs


# --- Services et révisions ----------------------------------------------------------------


def _storable_text(value) -> bool:
    """Faux si un texte du document ne peut être ni encodé en UTF-8 ni gardé par PostgreSQL."""
    if isinstance(value, str):
        return "\x00" not in value and not any(0xD800 <= ord(character) <= 0xDFFF for character in value)
    if isinstance(value, dict):
        return all(_storable_text(key) and _storable_text(item) for key, item in value.items())
    if isinstance(value, list):
        return all(_storable_text(item) for item in value)
    return True


def _valid_manifest(value):
    if not isinstance(value, dict):
        raise serializers.ValidationError("Le manifeste est un objet JSON.")
    if not _storable_text(value):
        raise serializers.ValidationError("Le manifeste contient un caractère nul ou un demi-caractère : texte invalide.")
    if len(canonical_json(value).encode("utf-8")) > MANIFEST_MAX_BYTES:
        raise serializers.ValidationError("Manifeste trop volumineux (1 Mio au plus).")
    return value


class ShowRevisionSummarySerializer(serializers.ModelSerializer):
    """Une révision sans son contenu : pour l'historique d'un service."""

    parent_number = serializers.IntegerField(source="parent.number", read_only=True, allow_null=True)
    author_email = serializers.CharField(source="author.email", read_only=True, allow_null=True)
    author_installation_name = serializers.CharField(source="author_installation.name", read_only=True, allow_null=True)

    class Meta:
        model = ShowRevision
        fields = ["id", "number", "checksum", "parent_number", "author_email", "author_installation",
                  "author_installation_name", "created_at"]
        read_only_fields = fields


class ShowRevisionSerializer(ShowRevisionSummarySerializer):
    class Meta(ShowRevisionSummarySerializer.Meta):
        fields = ShowRevisionSummarySerializer.Meta.fields + ["manifest"]
        read_only_fields = fields


class ShowSerializer(serializers.ModelSerializer):
    current_revision = serializers.IntegerField(source="current_revision_number", read_only=True)

    class Meta:
        model = Show
        fields = ["id", "title", "status", "current_revision", "created_at", "updated_at"]
        read_only_fields = fields


class ShowDetailSerializer(ShowSerializer):
    revision = serializers.SerializerMethodField()

    class Meta(ShowSerializer.Meta):
        fields = ShowSerializer.Meta.fields + ["revision"]
        read_only_fields = fields

    def get_revision(self, show) -> dict | None:
        revision = show.revisions.filter(number=show.current_revision_number).select_related("parent", "author").first()
        return ShowRevisionSerializer(revision).data if revision else None


class ShowCreateSerializer(serializers.Serializer):
    id = serializers.UUIDField(required=False, help_text="Identifiant stable fourni par le client (facultatif).")
    title = serializers.CharField(max_length=200)
    manifest = serializers.JSONField(required=False, validators=[_valid_manifest],
                                     help_text="S'il est fourni, il devient la révision 1.")


class RevisionCreateSerializer(serializers.Serializer):
    base_revision = serializers.IntegerField(min_value=0)
    manifest = serializers.JSONField(validators=[_valid_manifest])
    title = serializers.CharField(max_length=200, required=False)


# --- Médias ----------------------------------------------------------------------------------


class AssetSerializer(serializers.ModelSerializer):
    class Meta:
        model = LibraryAsset
        fields = ["id", "kind", "name", "mime", "size", "sha256", "provenance", "status", "revision", "created_at", "updated_at"]
        read_only_fields = fields


class UploadCreateSerializer(serializers.Serializer):
    name = serializers.CharField(max_length=200)
    kind = serializers.ChoiceField(choices=ASSET_KINDS)
    mime = serializers.RegexField(r"^[a-z0-9.+-]+/[a-z0-9.+-]+$", max_length=120)
    size = serializers.IntegerField(min_value=1)
    sha256 = serializers.RegexField(SHA256)
    provenance = serializers.DictField(required=False)

    def validate_provenance(self, value):
        allowed = {"source", "license", "rights_status"}
        if not _storable_text(value) or not all(isinstance(item, str) and len(item) <= 500 for item in value.values()):
            raise serializers.ValidationError("Chaque champ de provenance est un texte valide de 500 caractères au plus.")
        if set(value) - allowed:
            raise serializers.ValidationError("Champs permis : source, license, rights_status.")
        if value.get("rights_status", "unknown") not in RIGHTS:
            raise serializers.ValidationError("Statut de droits inconnu.")
        return {name: str(value[name])[:300] for name in value}


class SyncAssetAnnounceSerializer(UploadCreateSerializer):
    """Annonce d'un média par un poste : son identifiant est celui qu'il porte dans la bibliothèque du poste."""

    id = serializers.UUIDField(help_text="Identifiant du média dans la bibliothèque du poste : le même sur tous les postes.")


class UploadIntentSerializer(serializers.Serializer):
    asset = AssetSerializer()
    upload_url = serializers.CharField()
    upload_method = serializers.CharField()
    expires_at = serializers.DateTimeField()


# --- Postes Lyne Studio -------------------------------------------------------------------------


class InstallationSerializer(serializers.ModelSerializer):
    revoked = serializers.BooleanField(source="is_revoked", read_only=True)

    class Meta:
        model = StudioInstallation
        fields = ["id", "name", "platform", "app_version", "key_fingerprint", "last_sync_at", "revoked", "revoked_at", "created_at"]
        read_only_fields = fields


class InstallationEnrollSerializer(serializers.Serializer):
    name = serializers.CharField(max_length=120)
    platform = serializers.CharField(max_length=80, required=False, allow_blank=True)
    app_version = serializers.CharField(max_length=40, required=False, allow_blank=True)
    public_key = serializers.RegexField(r"^[A-Za-z0-9_-]{86,88}$", help_text="Clé publique P-256 non compressée, en base64url.")


# --- Audit et synchronisation -----------------------------------------------------------------------


class AuditEventSerializer(serializers.ModelSerializer):
    actor = serializers.SerializerMethodField()

    class Meta:
        model = AuditEvent
        fields = ["id", "action", "actor", "resource_type", "resource_id", "outcome", "metadata", "created_at"]
        read_only_fields = fields

    def get_actor(self, event) -> str:
        if event.actor_user_id:
            return f"user:{event.actor_user.email}"
        if event.actor_installation_id:
            return f"installation:{event.actor_installation.name}"
        return ""


class SyncOperationInputSerializer(serializers.Serializer):
    id = serializers.UUIDField(help_text="Identifiant stable de l'opération : la rend idempotente.")
    resource = serializers.ChoiceField(choices=["show"])
    resource_id = serializers.UUIDField()
    action = serializers.ChoiceField(choices=["create", "revise"])
    base_revision = serializers.IntegerField(min_value=0)
    title = serializers.CharField(max_length=200, required=False)
    manifest = serializers.JSONField(validators=[_valid_manifest])
    checksum = serializers.RegexField(SHA256)


class SyncBatchSerializer(serializers.Serializer):
    operations = SyncOperationInputSerializer(many=True, allow_empty=False, max_length=50)
