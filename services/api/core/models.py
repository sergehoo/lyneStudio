"""Modèle de données de l'API Lyne Admin.

Règles communes :
- identifiants UUID, dates en UTC ;
- toute donnée appartient à une organisation, et n'est jamais lue ni écrite
  sans passer par l'appartenance du demandeur à cette organisation ;
- une révision publiée est immuable ; le journal d'audit est en ajout seul
  (garantis aussi par des déclencheurs PostgreSQL, voir les migrations).
"""
import hashlib
import json
import uuid

from django.conf import settings
from django.contrib.auth.models import AbstractBaseUser, BaseUserManager, PermissionsMixin
from django.db import models
from django.utils import timezone


def canonical_json(value) -> str:
    """Forme canonique d'un document JSON : clés triées, sans espaces."""
    return json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=False)


def checksum_of(value) -> str:
    return hashlib.sha256(canonical_json(value).encode("utf-8")).hexdigest()


# --- Comptes --------------------------------------------------------------------


class UserManager(BaseUserManager):
    use_in_migrations = True

    def create_user(self, email: str, password: str | None = None, **extra):
        if not email:
            raise ValueError("L'adresse e-mail est obligatoire.")
        user = self.model(email=self.normalize(email), **extra)
        user.set_password(password)
        user.save(using=self._db)
        return user

    def create_superuser(self, email: str, password: str | None = None, **extra):
        extra.setdefault("is_staff", True)
        extra.setdefault("is_superuser", True)
        return self.create_user(email, password, **extra)

    @staticmethod
    def normalize(email: str) -> str:
        return email.strip().lower()

    def get_by_natural_key(self, email: str):
        return self.get(email=self.normalize(email))


class User(AbstractBaseUser, PermissionsMixin):
    """Compte d'une personne. L'adresse e-mail, normalisée, sert d'identifiant."""

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    email = models.EmailField(unique=True, max_length=254)
    display_name = models.CharField(max_length=120, blank=True)
    locale = models.CharField(max_length=12, default="fr")
    is_active = models.BooleanField(default=True)
    is_staff = models.BooleanField(default=False)
    date_joined = models.DateTimeField(default=timezone.now)

    objects = UserManager()
    USERNAME_FIELD = "email"
    REQUIRED_FIELDS: list[str] = []

    def save(self, *args, **kwargs):
        self.email = UserManager.normalize(self.email)
        super().save(*args, **kwargs)

    def __str__(self) -> str:
        return self.email


# --- Organisations ------------------------------------------------------------------


class Organization(models.Model):
    class Status(models.TextChoices):
        ACTIVE = "active"
        SUSPENDED = "suspended"

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    name = models.CharField(max_length=160)
    slug = models.SlugField(max_length=80, unique=True)
    timezone = models.CharField(max_length=64, default="UTC")
    language = models.CharField(max_length=12, default="fr")
    settings = models.JSONField(default=dict, blank=True)
    status = models.CharField(max_length=16, choices=Status.choices, default=Status.ACTIVE)
    created_at = models.DateTimeField(auto_now_add=True)
    updated_at = models.DateTimeField(auto_now=True)

    @property
    def etag(self) -> str:
        return f'"org-{int(self.updated_at.timestamp() * 1_000_000)}"'

    def __str__(self) -> str:
        return self.name


class Membership(models.Model):
    class Role(models.TextChoices):
        OWNER = "owner"
        ADMIN = "admin"
        EDITOR = "editor"
        OPERATOR = "operator"
        VIEWER = "viewer"

    class Status(models.TextChoices):
        INVITED = "invited"
        ACTIVE = "active"
        SUSPENDED = "suspended"

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="memberships")
    # Vide tant qu'une invitation n'a pas été acceptée : l'invitation est alors
    # portée par l'adresse, que le compte existe déjà ou non.
    user = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, blank=True, on_delete=models.CASCADE, related_name="memberships")
    invited_email = models.EmailField(max_length=254, blank=True)
    role = models.CharField(max_length=16, choices=Role.choices)
    status = models.CharField(max_length=16, choices=Status.choices, default=Status.ACTIVE)
    invited_by = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, blank=True, on_delete=models.SET_NULL, related_name="+")
    invited_at = models.DateTimeField(null=True, blank=True)
    joined_at = models.DateTimeField(null=True, blank=True)
    created_at = models.DateTimeField(auto_now_add=True)
    updated_at = models.DateTimeField(auto_now=True)

    class Meta:
        constraints = [
            models.UniqueConstraint(fields=["organization", "user"], condition=models.Q(user__isnull=False),
                                    name="one_membership_per_user_and_org"),
            models.UniqueConstraint(fields=["organization", "invited_email"], condition=models.Q(user__isnull=True),
                                    name="one_pending_invitation_per_email_and_org"),
        ]
        indexes = [models.Index(fields=["user", "status"]), models.Index(fields=["invited_email", "status"])]


# --- Postes Lyne Studio ----------------------------------------------------------------


class StudioInstallation(models.Model):
    """Poste Lyne Studio inscrit auprès d'une organisation pour la synchronisation.

    Distinct des télécommandes jumelées, qui ne sont connues que du poste.
    Seule la clé PUBLIQUE de l'installation est conservée.
    """

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="installations")
    name = models.CharField(max_length=120)
    platform = models.CharField(max_length=80, blank=True)
    app_version = models.CharField(max_length=40, blank=True)
    public_key = models.CharField(max_length=120)
    key_fingerprint = models.CharField(max_length=64)
    enrolled_by = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, on_delete=models.SET_NULL, related_name="+")
    last_sync_at = models.DateTimeField(null=True, blank=True)
    revoked_at = models.DateTimeField(null=True, blank=True)
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        constraints = [models.UniqueConstraint(fields=["organization", "key_fingerprint"], name="one_installation_per_key_and_org")]

    @property
    def is_revoked(self) -> bool:
        return self.revoked_at is not None

    @property
    def is_authenticated(self) -> bool:  # utilisé par DRF comme « demandeur authentifié »
        return True


# --- Médias --------------------------------------------------------------------------------


class LibraryAsset(models.Model):
    class Status(models.TextChoices):
        PENDING = "pending"  # téléversement annoncé, contenu pas encore vérifié
        READY = "ready"

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="assets")
    kind = models.CharField(max_length=16)
    name = models.CharField(max_length=200)
    mime = models.CharField(max_length=120)
    size = models.BigIntegerField()
    sha256 = models.CharField(max_length=64)
    storage_key = models.CharField(max_length=200, blank=True)
    provenance = models.JSONField(default=dict, blank=True)
    status = models.CharField(max_length=16, choices=Status.choices, default=Status.PENDING)
    revision = models.IntegerField(default=1)
    created_by = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, on_delete=models.SET_NULL, related_name="+")
    # Renseigné quand le média vient d'un poste Lyne Studio (synchronisation) plutôt que d'un membre.
    created_by_installation = models.ForeignKey("StudioInstallation", null=True, blank=True, on_delete=models.SET_NULL, related_name="+")
    created_at = models.DateTimeField(auto_now_add=True)
    updated_at = models.DateTimeField(auto_now=True)

    class Meta:
        indexes = [models.Index(fields=["organization", "status", "created_at"])]


class UploadIntent(models.Model):
    """Autorisation temporaire de téléverser le contenu d'un média annoncé."""

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    asset = models.OneToOneField(LibraryAsset, on_delete=models.CASCADE, related_name="upload")
    expires_at = models.DateTimeField()
    received_at = models.DateTimeField(null=True, blank=True)
    created_at = models.DateTimeField(auto_now_add=True)


# --- Services --------------------------------------------------------------------------------


class Show(models.Model):
    class Status(models.TextChoices):
        DRAFT = "draft"
        PUBLISHED = "published"
        ARCHIVED = "archived"

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="shows")
    title = models.CharField(max_length=200)
    status = models.CharField(max_length=16, choices=Status.choices, default=Status.DRAFT)
    created_by = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, on_delete=models.SET_NULL, related_name="+")
    current_revision_number = models.IntegerField(default=0)
    created_at = models.DateTimeField(auto_now_add=True)
    updated_at = models.DateTimeField(auto_now=True)

    class Meta:
        indexes = [models.Index(fields=["organization", "created_at"])]

    @property
    def etag(self) -> str:
        return f'"rev-{self.current_revision_number}"'


class ShowRevision(models.Model):
    """Révision publiée d'un service. Immuable : une modification crée une nouvelle révision."""

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    show = models.ForeignKey(Show, on_delete=models.CASCADE, related_name="revisions")
    number = models.IntegerField()
    manifest = models.JSONField()
    checksum = models.CharField(max_length=64)
    parent = models.ForeignKey("self", null=True, blank=True, on_delete=models.PROTECT, related_name="children")
    author = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, on_delete=models.SET_NULL, related_name="+")
    author_installation = models.ForeignKey(StudioInstallation, null=True, on_delete=models.SET_NULL, related_name="+")
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        constraints = [models.UniqueConstraint(fields=["show", "number"], name="one_revision_per_number")]
        ordering = ["number"]

    def save(self, *args, **kwargs):
        if not self._state.adding:
            raise ValueError("Une révision publiée est immuable.")
        super().save(*args, **kwargs)

    def delete(self, *args, **kwargs):
        raise ValueError("Une révision publiée ne se supprime pas.")


# --- Synchronisation ----------------------------------------------------------------------------


class ChangeLogEntry(models.Model):
    """Fil ordonné des changements d'une organisation : le curseur de synchronisation."""

    id = models.BigAutoField(primary_key=True)
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="changes")
    resource_type = models.CharField(max_length=24)
    resource_id = models.UUIDField()
    revision = models.IntegerField(default=0)
    change = models.CharField(max_length=16)
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        indexes = [models.Index(fields=["organization", "id"])]


class SyncNonce(models.Model):
    """Aléa déjà présenté par un poste : une requête signée ne peut pas être rejouée."""

    id = models.BigAutoField(primary_key=True)
    installation = models.ForeignKey(StudioInstallation, on_delete=models.CASCADE, related_name="+")
    nonce = models.CharField(max_length=64)
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        constraints = [models.UniqueConstraint(fields=["installation", "nonce"], name="one_use_per_sync_nonce")]


class SyncOperation(models.Model):
    """Opération envoyée par un poste. Son identifiant la rend idempotente."""

    class Result(models.TextChoices):
        APPLIED = "applied"
        CONFLICT = "conflict"
        REJECTED = "rejected"

    id = models.UUIDField(primary_key=True, default=uuid.uuid4, editable=False)
    operation_id = models.UUIDField()  # fourni par le poste, stable d'un envoi à l'autre
    installation = models.ForeignKey(StudioInstallation, on_delete=models.CASCADE, related_name="operations")
    organization = models.ForeignKey(Organization, on_delete=models.CASCADE, related_name="+")
    resource_type = models.CharField(max_length=24)
    resource_id = models.UUIDField()
    action = models.CharField(max_length=24)
    base_revision = models.IntegerField(default=0)
    checksum = models.CharField(max_length=64)
    result = models.CharField(max_length=16, choices=Result.choices)
    detail = models.JSONField(default=dict, blank=True)
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        # Propre à l'organisation : un identifiant ne dit rien de ce qu'une autre organisation a envoyé.
        constraints = [models.UniqueConstraint(fields=["organization", "operation_id"], name="one_result_per_sync_operation")]


class IdempotencyRecord(models.Model):
    """Réponse déjà donnée à une requête portant un en-tête Idempotency-Key."""

    id = models.BigAutoField(primary_key=True)
    actor = models.CharField(max_length=80)  # « user:<id> » ou « installation:<id> »
    method = models.CharField(max_length=8)
    path = models.CharField(max_length=300)
    key = models.CharField(max_length=128)
    request_hash = models.CharField(max_length=64)
    status_code = models.IntegerField()
    body = models.JSONField()
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        constraints = [models.UniqueConstraint(fields=["actor", "method", "path", "key"], name="one_answer_per_idempotency_key")]


# --- Audit ---------------------------------------------------------------------------------------------


class AuditEvent(models.Model):
    """Journal d'audit, en ajout seul, aux métadonnées minimales (jamais de secret ni de contenu)."""

    id = models.BigAutoField(primary_key=True)
    organization = models.ForeignKey(Organization, null=True, on_delete=models.CASCADE, related_name="audit_events")
    actor_user = models.ForeignKey(settings.AUTH_USER_MODEL, null=True, on_delete=models.SET_NULL, related_name="+")
    actor_installation = models.ForeignKey(StudioInstallation, null=True, on_delete=models.SET_NULL, related_name="+")
    action = models.CharField(max_length=48)
    resource_type = models.CharField(max_length=24, blank=True)
    resource_id = models.CharField(max_length=64, blank=True)
    outcome = models.CharField(max_length=24, default="ok")
    metadata = models.JSONField(default=dict, blank=True)
    created_at = models.DateTimeField(auto_now_add=True)

    class Meta:
        indexes = [models.Index(fields=["organization", "id"])]
