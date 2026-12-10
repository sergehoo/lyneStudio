"""Points d'entrée de l'API Lyne Admin, version 1.

Aucun d'eux ne pilote le direct : les commandes de régie (suivant, noir…)
restent exclusivement sur l'API locale de Lyne Studio.
"""
from datetime import timedelta

from django.conf import settings
from django.contrib.auth import authenticate, login, logout
from django.core import signing
from django.db import IntegrityError, transaction
from django.http import JsonResponse
from django.middleware.csrf import get_token
from django.utils import timezone
from django.utils.decorators import method_decorator
from django.views import View
from django.views.decorators.csrf import csrf_exempt, csrf_protect, ensure_csrf_cookie
from drf_spectacular.utils import OpenApiParameter, OpenApiResponse, extend_schema, inline_serializer
from rest_framework import serializers as drf_serializers
from rest_framework import status
from rest_framework.pagination import CursorPagination
from rest_framework.permissions import AllowAny
from rest_framework.response import Response
from rest_framework.views import APIView

from . import audit, locks, p256
from .idempotency import idempotent
from .models import (
    AuditEvent,
    ChangeLogEntry,
    LibraryAsset,
    Membership,
    Organization,
    Show,
    ShowRevision,
    StudioInstallation,
    UploadIntent,
    UserManager,
    checksum_of,
)
from .permissions import access, require
from .problems import PROBLEM_CONTENT_TYPE, Problem, problem_body
from .serializers import (
    AssetSerializer,
    AuditEventSerializer,
    InstallationEnrollSerializer,
    InstallationSerializer,
    InviteSerializer,
    LoginSerializer,
    MemberSerializer,
    MemberUpdateSerializer,
    MembershipSummarySerializer,
    MeSerializer,
    OrganizationSerializer,
    OrganizationUpdateSerializer,
    RevisionCreateSerializer,
    ShowCreateSerializer,
    ShowDetailSerializer,
    ShowRevisionSerializer,
    ShowRevisionSummarySerializer,
    ShowSerializer,
    UploadCreateSerializer,
    UploadIntentSerializer,
    UserSerializer,
)
from .storage import storage

PROBLEM = OpenApiResponse(description="Erreur au format application/problem+json, avec un `code` stable.")
IDEMPOTENCY_HEADER = OpenApiParameter("Idempotency-Key", str, OpenApiParameter.HEADER, required=True,
                                      description="Clé stable : une requête rejouée reçoit la réponse d'origine.")
IF_MATCH_HEADER = OpenApiParameter("If-Match", str, OpenApiParameter.HEADER, required=True,
                                   description="ETag de la ressource telle que le client l'a lue.")


class Page(CursorPagination):
    page_size = 50
    max_page_size = 200
    page_size_query_param = "limit"
    ordering = ("-created_at", "-id")


def paginated(view, request, queryset, serializer_class):
    paginator = Page()
    page = paginator.paginate_queryset(queryset, request, view=view)
    return paginator.get_paginated_response(serializer_class(page, many=True).data)


def log_change(organization, resource_type: str, resource_id, revision: int, change: str) -> None:
    locks.hold_changes(organization)  # déjà tenu par la vue ; repris ici pour qu'aucune écriture n'y échappe
    ChangeLogEntry.objects.create(organization=organization, resource_type=resource_type, resource_id=resource_id,
                                  revision=revision, change=change)


# --- Session -------------------------------------------------------------------------


@method_decorator(ensure_csrf_cookie, name="dispatch")
class CsrfView(APIView):
    """Dépose le cookie anti-CSRF et renvoie le jeton à joindre aux requêtes d'écriture."""

    authentication_classes: list = []
    permission_classes = [AllowAny]

    @extend_schema(responses=inline_serializer("CsrfToken", {"csrf_token": drf_serializers.CharField()}))
    def get(self, request):
        return Response({"csrf_token": get_token(request)})


@method_decorator(csrf_protect, name="dispatch")
class LoginView(APIView):
    """Ouvre une session par cookie (Secure, HttpOnly, SameSite). Aucun jeton n'est renvoyé."""

    authentication_classes: list = []
    permission_classes = [AllowAny]
    throttle_scope = "login"

    @extend_schema(request=LoginSerializer, responses={200: UserSerializer, 401: PROBLEM})
    def post(self, request):
        data = LoginSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        email = UserManager.normalize(data.validated_data["email"])
        user = authenticate(request, username=email, password=data.validated_data["password"])
        if user is None:
            audit.record("auth.login", outcome="refused")
            # Même réponse que le compte existe ou non.
            raise Problem(401, "invalid_credentials", "Identifiants refusés", "Adresse e-mail ou mot de passe incorrect.")
        login(request, user)
        audit.record("auth.login", actor=user)
        return Response(UserSerializer(user).data)


class LogoutView(APIView):
    @extend_schema(request=None, responses={204: None})
    def post(self, request):
        logout(request)
        return Response(status=status.HTTP_204_NO_CONTENT)


class MeView(APIView):
    @extend_schema(responses=MeSerializer)
    def get(self, request):
        memberships = Membership.objects.select_related("organization").filter(
            user=request.user, status=Membership.Status.ACTIVE, organization__status=Organization.Status.ACTIVE)
        invitations = Membership.objects.select_related("organization").filter(
            status=Membership.Status.INVITED, user__isnull=True, invited_email=request.user.email)
        return Response(MeSerializer({"user": request.user, "organizations": memberships, "invitations": invitations}).data)


class InvitationAcceptView(APIView):
    """Accepte une invitation adressée à l'adresse e-mail du compte connecté."""

    @extend_schema(request=None, responses={200: MembershipSummarySerializer, 404: PROBLEM})
    def post(self, request, membership_id):
        invitation = Membership.objects.select_for_update(of=("self",)).select_related("organization").filter(
            pk=membership_id, status=Membership.Status.INVITED, user__isnull=True, invited_email=request.user.email).first()
        if invitation is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Cette invitation n'existe pas ou ne vous est pas adressée.")
        if Membership.objects.filter(organization=invitation.organization, user=request.user).exists():
            raise Problem(409, "already_member", "Déjà membre", "Ce compte appartient déjà à cette organisation.")
        invitation.user = request.user
        invitation.status = Membership.Status.ACTIVE
        invitation.joined_at = timezone.now()
        invitation.save()
        audit.record("member.joined", organization=invitation.organization, actor=request.user,
                     resource_type="membership", resource_id=invitation.id, role=invitation.role)
        return Response(MembershipSummarySerializer(invitation).data)


# --- Organisations ---------------------------------------------------------------------


class OrganizationListView(APIView):
    @extend_schema(responses=MembershipSummarySerializer(many=True))
    def get(self, request):
        memberships = Membership.objects.select_related("organization").filter(
            user=request.user, status=Membership.Status.ACTIVE, organization__status=Organization.Status.ACTIVE
        ).order_by("organization__name")
        return Response(MembershipSummarySerializer(memberships, many=True).data)

    @extend_schema(request=OrganizationSerializer, responses={201: OrganizationSerializer, 409: PROBLEM})
    def post(self, request):
        data = OrganizationSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        try:
            with transaction.atomic():
                organization = data.save()
        except IntegrityError as error:
            raise Problem(409, "slug_taken", "Identifiant déjà pris", "Ce nom court d'organisation est déjà utilisé.") from error
        Membership.objects.create(organization=organization, user=request.user, role=Membership.Role.OWNER,
                                  status=Membership.Status.ACTIVE, joined_at=timezone.now())
        audit.record("organization.created", organization=organization, actor=request.user,
                     resource_type="organization", resource_id=organization.id)
        return Response(OrganizationSerializer(organization).data, status=status.HTTP_201_CREATED, headers={"ETag": organization.etag})


class OrganizationDetailView(APIView):
    @extend_schema(responses={200: OrganizationSerializer, 404: PROBLEM})
    def get(self, request, org_id):
        membership = access(request.user, org_id, "org.settings.read")
        return Response(OrganizationSerializer(membership.organization).data, headers={"ETag": membership.organization.etag})

    @extend_schema(parameters=[IF_MATCH_HEADER], request=OrganizationUpdateSerializer,
                   responses={200: OrganizationSerializer, 412: PROBLEM, 428: PROBLEM})
    def patch(self, request, org_id):
        access(request.user, org_id, "org.settings.write")
        organization = Organization.objects.select_for_update().get(pk=org_id)
        supplied = request.headers.get("If-Match", "")
        if not supplied:
            raise Problem(428, "precondition_required", "En-tête If-Match requis",
                          "Lisez d'abord l'organisation, puis renvoyez son ETag dans If-Match.")
        if supplied != organization.etag:
            raise Problem(412, "precondition_failed", "L'organisation a changé",
                          "Elle a été modifiée depuis votre lecture : relisez-la avant de la modifier.", current_etag=organization.etag)
        data = OrganizationUpdateSerializer(organization, data=request.data, partial=True)
        data.is_valid(raise_exception=True)
        organization = data.save()
        audit.record("organization.updated", organization=organization, actor=request.user,
                     resource_type="organization", resource_id=organization.id, fields=",".join(sorted(data.validated_data)))
        return Response(OrganizationSerializer(organization).data, headers={"ETag": organization.etag})


# --- Membres -----------------------------------------------------------------------------


def _active_owner_count(organization) -> int:
    return Membership.objects.filter(organization=organization, role=Membership.Role.OWNER, status=Membership.Status.ACTIVE).count()


class MemberListView(APIView):
    @extend_schema(responses=MemberSerializer(many=True))
    def get(self, request, org_id):
        membership = access(request.user, org_id, "members.read")
        members = Membership.objects.select_related("user").filter(organization=membership.organization).order_by("created_at")
        return Response(MemberSerializer(members, many=True).data)

    @extend_schema(request=InviteSerializer, responses={201: MemberSerializer, 409: PROBLEM},
                   description="Enregistre une invitation pour une adresse e-mail. Aucun e-mail n'est envoyé : la personne "
                               "la voit dans GET /me une fois connectée. La réponse est la même que le compte existe ou non.")
    def post(self, request, org_id):
        membership = access(request.user, org_id, "members.invite")
        data = InviteSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        email = UserManager.normalize(data.validated_data["email"])
        role = data.validated_data["role"]
        if role == Membership.Role.OWNER:
            require(membership, "owners.manage")
        organization = membership.organization
        if Membership.objects.filter(organization=organization, user__email=email).exists() or Membership.objects.filter(
                organization=organization, user__isnull=True, invited_email=email).exists():
            raise Problem(409, "already_member", "Déjà membre ou invité", "Cette adresse est déjà membre ou invitée dans cette organisation.")
        invitation = Membership.objects.create(organization=organization, invited_email=email, role=role,
                                               status=Membership.Status.INVITED, invited_by=request.user, invited_at=timezone.now())
        audit.record("member.invited", organization=organization, actor=request.user, resource_type="membership",
                     resource_id=invitation.id, role=role)
        return Response(MemberSerializer(invitation).data, status=status.HTTP_201_CREATED)


class MemberDetailView(APIView):
    def _target(self, request, org_id, member_id):
        membership = access(request.user, org_id, "members.manage")
        target = Membership.objects.select_for_update(of=("self",)).select_related("user").filter(
            pk=member_id, organization=membership.organization).first()
        if target is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Ce membre n'existe pas dans cette organisation.")
        if target.role == Membership.Role.OWNER:
            require(membership, "owners.manage")
        return membership, target

    def _keep_an_owner(self, target, becomes_owner: bool, stays_active: bool) -> None:
        losing = target.role == Membership.Role.OWNER and target.status == Membership.Status.ACTIVE and not (becomes_owner and stays_active)
        if losing and _active_owner_count(target.organization) <= 1:
            raise Problem(409, "last_owner", "Dernier propriétaire",
                          "Une organisation garde toujours au moins un propriétaire actif : nommez-en un autre d'abord.")

    @extend_schema(request=MemberUpdateSerializer, responses={200: MemberSerializer, 409: PROBLEM})
    def patch(self, request, org_id, member_id):
        membership, target = self._target(request, org_id, member_id)
        data = MemberUpdateSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        role = data.validated_data.get("role", target.role)
        new_status = data.validated_data.get("status", target.status)
        if role == Membership.Role.OWNER:
            require(membership, "owners.manage")
        if target.status == Membership.Status.INVITED and "status" in data.validated_data:
            raise Problem(409, "invitation_pending", "Invitation en attente",
                          "Seule la personne invitée peut accepter son invitation.")
        self._keep_an_owner(target, role == Membership.Role.OWNER, new_status == Membership.Status.ACTIVE)
        target.role = role
        target.status = new_status
        target.save()
        audit.record("member.updated", organization=target.organization, actor=request.user, resource_type="membership",
                     resource_id=target.id, role=role, status=new_status)
        return Response(MemberSerializer(target).data)

    @extend_schema(responses={204: None, 409: PROBLEM})
    def delete(self, request, org_id, member_id):
        _, target = self._target(request, org_id, member_id)
        self._keep_an_owner(target, becomes_owner=False, stays_active=False)
        organization = target.organization
        target_id = target.id
        target.delete()
        audit.record("member.removed", organization=organization, actor=request.user, resource_type="membership", resource_id=target_id)
        return Response(status=status.HTTP_204_NO_CONTENT)


# --- Services et révisions -------------------------------------------------------------------


def revision_conflict(show: Show, submitted_base: int) -> Problem:
    current = show.revisions.filter(number=show.current_revision_number).first()
    return Problem(
        409, "revision_conflict", "La révision du service a changé",
        "Conservez vos changements locaux puis choisissez comment les fusionner.",
        current_revision=show.current_revision_number, submitted_base_revision=submitted_base,
        current_revision_id=str(current.id) if current else None, current_checksum=current.checksum if current else None,
    )


def publish_revision(show: Show, manifest: dict, base_revision: int, *, author=None, installation=None, title: str | None = None) -> ShowRevision:
    """Publie une révision immuable au-dessus de `base_revision`, ou signale le conflit.

    `show` doit avoir été lu avec select_for_update : deux publications
    concurrentes ne peuvent pas obtenir le même numéro.
    """
    if base_revision != show.current_revision_number:
        raise revision_conflict(show, base_revision)
    parent = show.revisions.filter(number=show.current_revision_number).first()
    revision = ShowRevision.objects.create(show=show, number=show.current_revision_number + 1, manifest=manifest,
                                           checksum=checksum_of(manifest), parent=parent, author=author,
                                           author_installation=installation)
    show.current_revision_number = revision.number
    show.status = Show.Status.PUBLISHED
    if title:
        show.title = title
    show.save()
    log_change(show.organization, "show", show.id, revision.number, "revised" if revision.number > 1 else "created")
    return revision


def show_or_404(organization, show_id, *, lock: bool = False) -> Show:
    queryset = Show.objects.select_for_update() if lock else Show.objects
    show = queryset.filter(pk=show_id, organization=organization).first()
    if show is None:
        raise Problem(404, "not_found", "Ressource introuvable", "Ce service n'existe pas dans cette organisation.")
    return show


class ShowListView(APIView):
    @extend_schema(responses=ShowSerializer(many=True), parameters=[OpenApiParameter("cursor", str), OpenApiParameter("limit", int)])
    def get(self, request, org_id):
        membership = access(request.user, org_id, "shows.read")
        return paginated(self, request, Show.objects.filter(organization=membership.organization), ShowSerializer)

    @extend_schema(request=ShowCreateSerializer, responses={201: ShowDetailSerializer, 409: PROBLEM})
    def post(self, request, org_id):
        membership = access(request.user, org_id, "shows.write")
        data = ShowCreateSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        fields = {"organization": membership.organization, "title": data.validated_data["title"], "created_by": request.user}
        if "id" in data.validated_data:
            fields["id"] = data.validated_data["id"]
        locks.hold_changes(membership.organization)
        try:
            with transaction.atomic():
                show = Show.objects.create(**fields)
        except IntegrityError as error:
            raise Problem(409, "already_exists", "Identifiant déjà utilisé", "Un service porte déjà cet identifiant.") from error
        if "manifest" in data.validated_data:
            publish_revision(show, data.validated_data["manifest"], 0, author=request.user)
        else:
            log_change(show.organization, "show", show.id, 0, "created")
        audit.record("show.created", organization=show.organization, actor=request.user, resource_type="show", resource_id=show.id)
        return Response(ShowDetailSerializer(show).data, status=status.HTTP_201_CREATED, headers={"ETag": show.etag})


class ShowDetailView(APIView):
    @extend_schema(responses={200: ShowDetailSerializer, 404: PROBLEM})
    def get(self, request, org_id, show_id):
        membership = access(request.user, org_id, "shows.read")
        show = show_or_404(membership.organization, show_id)
        return Response(ShowDetailSerializer(show).data, headers={"ETag": show.etag})


class ShowRevisionView(APIView):
    @extend_schema(responses=ShowRevisionSummarySerializer(many=True),
                   description="Historique des révisions d'un service, de la plus récente à la plus ancienne, sans leur contenu.")
    def get(self, request, org_id, show_id):
        membership = access(request.user, org_id, "shows.read")
        show = show_or_404(membership.organization, show_id)
        revisions = show.revisions.select_related("parent", "author", "author_installation").order_by("-number")
        return Response(ShowRevisionSummarySerializer(revisions, many=True).data)

    @extend_schema(parameters=[IDEMPOTENCY_HEADER, IF_MATCH_HEADER], request=RevisionCreateSerializer,
                   responses={201: ShowDetailSerializer, 409: PROBLEM, 428: PROBLEM},
                   description="Publie une révision immuable. Si la base n'est plus la révision courante, répond 409 "
                               "`revision_conflict` sans rien enregistrer : le contenu du client est préservé chez lui.")
    @idempotent
    def post(self, request, org_id, show_id):
        membership = access(request.user, org_id, "shows.write")
        locks.hold_changes(membership.organization)
        show = show_or_404(membership.organization, show_id, lock=True)
        data = RevisionCreateSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        supplied = request.headers.get("If-Match", "")
        if not supplied:
            raise Problem(428, "precondition_required", "En-tête If-Match requis",
                          "Lisez d'abord le service, puis renvoyez son ETag dans If-Match.")
        base = data.validated_data["base_revision"]
        if supplied != show.etag:
            audit.record("show.revision_conflict", organization=show.organization, actor=request.user, resource_type="show",
                         resource_id=show.id, outcome="conflict", base_revision=base, current_revision=show.current_revision_number)
            raise revision_conflict(show, base)
        try:
            revision = publish_revision(show, data.validated_data["manifest"], base, author=request.user,
                                        title=data.validated_data.get("title"))
        except Problem:
            audit.record("show.revision_conflict", organization=show.organization, actor=request.user, resource_type="show",
                         resource_id=show.id, outcome="conflict", base_revision=base, current_revision=show.current_revision_number)
            raise
        audit.record("show.revised", organization=show.organization, actor=request.user, resource_type="show",
                     resource_id=show.id, revision=revision.number)
        return Response(ShowDetailSerializer(show).data, status=status.HTTP_201_CREATED, headers={"ETag": show.etag})


class ShowRevisionDetailView(APIView):
    @extend_schema(responses={200: ShowRevisionSerializer, 404: PROBLEM},
                   description="Une révision d'un service, avec son contenu. Une révision publiée ne change jamais.")
    def get(self, request, org_id, show_id, number):
        membership = access(request.user, org_id, "shows.read")
        show = show_or_404(membership.organization, show_id)
        revision = show.revisions.select_related("parent", "author", "author_installation").filter(number=number).first()
        if revision is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Cette révision n'existe pas.")
        return Response(ShowRevisionSerializer(revision).data)


# --- Médias ---------------------------------------------------------------------------------------

UPLOAD_SIGNER = signing.TimestampSigner(salt="lyne.upload-intent")


def upload_url(request, intent: UploadIntent) -> str:
    return request.build_absolute_uri(f"/api/v1/uploads/{intent.id}?signature={UPLOAD_SIGNER.sign(str(intent.id))}")


class AssetListView(APIView):
    @extend_schema(responses=AssetSerializer(many=True),
                   parameters=[OpenApiParameter("cursor", str), OpenApiParameter("limit", int),
                               OpenApiParameter("status", str, enum=["ready", "pending"])])
    def get(self, request, org_id):
        membership = access(request.user, org_id, "assets.read")
        wanted = request.query_params.get("status", LibraryAsset.Status.READY)
        if wanted not in LibraryAsset.Status.values:
            raise Problem(400, "validation_error", "Données invalides", "État de média inconnu.")
        return paginated(self, request, LibraryAsset.objects.filter(organization=membership.organization, status=wanted), AssetSerializer)


class AssetUploadView(APIView):
    @extend_schema(request=UploadCreateSerializer, responses={201: UploadIntentSerializer, 413: PROBLEM},
                   description="Annonce un média et renvoie une adresse de téléversement temporaire et signée. Le contenu "
                               "est ensuite envoyé par PUT à cette adresse, puis vérifié par l'appel « complete ».")
    def post(self, request, org_id):
        membership = access(request.user, org_id, "assets.write")
        data = UploadCreateSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        if data.validated_data["size"] > settings.LYNE_UPLOAD_MAX_BYTES:
            raise Problem(413, "asset_too_large", "Média trop volumineux",
                          f"La taille maximale est de {settings.LYNE_UPLOAD_MAX_BYTES} octets.")
        asset = LibraryAsset.objects.create(
            organization=membership.organization, created_by=request.user, kind=data.validated_data["kind"],
            name=data.validated_data["name"], mime=data.validated_data["mime"], size=data.validated_data["size"],
            sha256=data.validated_data["sha256"], provenance=data.validated_data.get("provenance", {}))
        # La clé de stockage ne vient jamais du client.
        asset.storage_key = f"{asset.organization_id}/{asset.id}"
        asset.save(update_fields=["storage_key"])
        intent = UploadIntent.objects.create(asset=asset, expires_at=timezone.now() + timedelta(seconds=settings.LYNE_UPLOAD_URL_SECONDS))
        audit.record("asset.upload_started", organization=asset.organization, actor=request.user, resource_type="asset",
                     resource_id=asset.id, size=asset.size, mime=asset.mime)
        body = UploadIntentSerializer({"asset": asset, "upload_url": upload_url(request, intent), "upload_method": "PUT",
                                       "expires_at": intent.expires_at}).data
        return Response(body, status=status.HTTP_201_CREATED)


@method_decorator(csrf_exempt, name="dispatch")
class UploadContentView(View):
    """Reçoit le contenu d'un média à l'adresse temporaire signée.

    La signature de l'adresse tient lieu d'autorisation : pas de cookie ici,
    donc pas de protection CSRF à appliquer. Le contenu est lu en flux, sans
    jamais dépasser la taille annoncée.
    """

    def _problem(self, request, status_code, code, title, detail):
        return JsonResponse(problem_body(request, status_code, code, title, detail), status=status_code, content_type=PROBLEM_CONTENT_TYPE)

    def put(self, request, intent_id):
        try:
            signed_id = UPLOAD_SIGNER.unsign(request.GET.get("signature", ""), max_age=settings.LYNE_UPLOAD_URL_SECONDS)
        except signing.BadSignature:
            return self._problem(request, 403, "upload_url_invalid", "Adresse de téléversement invalide",
                                 "Cette adresse est expirée ou n'a pas été émise par ce serveur.")
        intent = UploadIntent.objects.select_for_update(of=("self",)).select_related("asset").filter(pk=intent_id).first()
        if intent is None or signed_id != str(intent.id) or intent.expires_at < timezone.now():
            return self._problem(request, 403, "upload_url_invalid", "Adresse de téléversement invalide",
                                 "Cette adresse est expirée ou n'a pas été émise par ce serveur.")
        asset = intent.asset
        if asset.status != LibraryAsset.Status.PENDING or intent.received_at is not None:
            return self._problem(request, 409, "upload_already_received", "Contenu déjà reçu",
                                 "Cette adresse a déjà servi : annoncez un nouveau média.")
        if request.content_type != asset.mime:
            return self._problem(request, 415, "unexpected_media_type", "Type de contenu inattendu",
                                 f"Le type annoncé était {asset.mime}.")
        try:
            stored = storage().write(asset.storage_key, iter(lambda: request.read(64 * 1024), b""), max_bytes=asset.size)
        except OverflowError:
            return self._problem(request, 413, "asset_too_large", "Contenu plus volumineux qu'annoncé",
                                 "Le téléversement a été interrompu et rien n'est conservé.")
        intent.received_at = timezone.now()
        intent.save(update_fields=["received_at"])
        return JsonResponse({"received_bytes": stored.size}, status=200)


def complete_asset(asset: LibraryAsset, actor) -> LibraryAsset:
    """Vérifie la taille et l'empreinte du contenu reçu, puis rend le média disponible.

    L'appelant tient le verrou des changements de l'organisation et la ligne du
    média. Un contenu qui diffère de l'annonce est supprimé, et le refus dit
    pourquoi. `actor` est un compte ou un poste.
    """
    if asset.status == LibraryAsset.Status.READY:
        return asset
    stored = storage().inspect(asset.storage_key)
    if stored is None:
        raise Problem(422, "upload_missing", "Contenu non reçu", "Aucun contenu n'a été téléversé pour ce média.")
    if stored.size != asset.size or stored.sha256 != asset.sha256:
        storage().delete(asset.storage_key)
        UploadIntent.objects.filter(asset=asset).update(received_at=None)
        audit.record("asset.upload_rejected", organization=asset.organization, actor=actor, resource_type="asset",
                     resource_id=asset.id, outcome="rejected", expected_size=asset.size, received_size=stored.size)
        raise Problem(422, "checksum_mismatch", "Contenu différent de l'annonce",
                      "La taille ou l'empreinte du contenu reçu ne correspond pas : il a été supprimé.",
                      expected_size=asset.size, received_size=stored.size)
    asset.status = LibraryAsset.Status.READY
    asset.save(update_fields=["status", "updated_at"])
    log_change(asset.organization, "asset", asset.id, asset.revision, "created")
    audit.record("asset.ready", organization=asset.organization, actor=actor, resource_type="asset", resource_id=asset.id)
    return asset


class AssetCompleteView(APIView):
    @extend_schema(parameters=[IDEMPOTENCY_HEADER], request=None, responses={200: AssetSerializer, 422: PROBLEM},
                   description="Vérifie la taille et l'empreinte SHA-256 du contenu reçu, puis rend le média disponible. "
                               "En cas d'écart, le contenu est supprimé et le média reste indisponible.")
    @idempotent
    def post(self, request, org_id, asset_id):
        membership = access(request.user, org_id, "assets.write")
        locks.hold_changes(membership.organization)
        asset = LibraryAsset.objects.select_for_update().filter(pk=asset_id, organization=membership.organization).first()
        if asset is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Ce média n'existe pas dans cette organisation.")
        return Response(AssetSerializer(complete_asset(asset, request.user)).data)


# --- Postes Lyne Studio ----------------------------------------------------------------------------


class InstallationListView(APIView):
    @extend_schema(responses=InstallationSerializer(many=True))
    def get(self, request, org_id):
        membership = access(request.user, org_id, "devices.read")
        installations = StudioInstallation.objects.filter(organization=membership.organization).order_by("created_at")
        return Response(InstallationSerializer(installations, many=True).data)

    @extend_schema(request=InstallationEnrollSerializer, responses={201: InstallationSerializer, 409: PROBLEM},
                   description="Inscrit un poste Lyne Studio par sa clé PUBLIQUE. Le poste signera ensuite ses requêtes de "
                               "synchronisation avec la clé privée correspondante, qui ne quitte jamais le poste.")
    def post(self, request, org_id):
        membership = access(request.user, org_id, "devices.enroll")
        data = InstallationEnrollSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        raw = p256.decode_base64url(data.validated_data["public_key"])
        if not p256.is_valid_public_key(raw):
            raise Problem(400, "invalid_public_key", "Clé publique invalide",
                          "Une clé P-256 non compressée (65 octets, en base64url) est attendue.")
        try:
            with transaction.atomic():
                installation = StudioInstallation.objects.create(
                    organization=membership.organization, name=data.validated_data["name"],
                    platform=data.validated_data.get("platform", ""), app_version=data.validated_data.get("app_version", ""),
                    public_key=p256.encode_base64url(raw), key_fingerprint=p256.fingerprint(raw), enrolled_by=request.user)
        except IntegrityError as error:
            raise Problem(409, "already_enrolled", "Poste déjà inscrit", "Cette clé est déjà inscrite dans cette organisation.") from error
        audit.record("installation.enrolled", organization=installation.organization, actor=request.user,
                     resource_type="installation", resource_id=installation.id, name=installation.name)
        return Response(InstallationSerializer(installation).data, status=status.HTTP_201_CREATED)


class InstallationDetailView(APIView):
    @extend_schema(responses={204: None, 404: PROBLEM},
                   description="Révoque un poste : il ne peut plus se synchroniser. Sans effet sur le direct du poste.")
    def delete(self, request, org_id, installation_id):
        membership = access(request.user, org_id, "devices.revoke")
        installation = StudioInstallation.objects.select_for_update().filter(pk=installation_id, organization=membership.organization).first()
        if installation is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Ce poste n'existe pas dans cette organisation.")
        if installation.revoked_at is None:
            installation.revoked_at = timezone.now()
            installation.save(update_fields=["revoked_at"])
            audit.record("installation.revoked", organization=installation.organization, actor=request.user,
                         resource_type="installation", resource_id=installation.id)
        return Response(status=status.HTTP_204_NO_CONTENT)


# --- Audit --------------------------------------------------------------------------------------------


class AuditView(APIView):
    @extend_schema(parameters=[OpenApiParameter("cursor", int, description="Renvoie les événements antérieurs à cet identifiant."),
                               OpenApiParameter("limit", int)],
                   responses=inline_serializer("AuditPage", {
                       "events": AuditEventSerializer(many=True),
                       "next_cursor": drf_serializers.IntegerField(allow_null=True),
                   }))
    def get(self, request, org_id):
        membership = access(request.user, org_id, "audit.read")
        try:
            limit = max(1, min(int(request.query_params.get("limit", 50)), 200))
            cursor = int(request.query_params["cursor"]) if "cursor" in request.query_params else None
        except ValueError as error:
            raise Problem(400, "validation_error", "Données invalides", "Curseur ou limite invalide.") from error
        events = AuditEvent.objects.select_related("actor_user", "actor_installation").filter(organization=membership.organization)
        if cursor is not None:
            events = events.filter(id__lt=cursor)
        page = list(events.order_by("-id")[: limit + 1])
        more = len(page) > limit
        page = page[:limit]
        return Response({"events": AuditEventSerializer(page, many=True).data, "next_cursor": page[-1].id if more and page else None})


def csrf_failure(request, reason=""):
    """Refus anti-CSRF au même format que les autres erreurs (au lieu de la page HTML de Django)."""
    body = problem_body(request, 403, "csrf_failed", "Vérification anti-CSRF refusée",
                        "Jeton anti-CSRF absent ou invalide, ou origine de la requête non reconnue.")
    return JsonResponse(body, status=403, content_type=PROBLEM_CONTENT_TYPE)


def not_found(request, exception=None):
    body = problem_body(request, 404, "not_found", "Ressource introuvable", "Cette adresse n'existe pas.")
    return JsonResponse(body, status=404, content_type=PROBLEM_CONTENT_TYPE)


def server_error(request):
    body = problem_body(request, 500, "internal_error", "Erreur interne", "Une erreur inattendue est survenue.")
    return JsonResponse(body, status=500, content_type=PROBLEM_CONTENT_TYPE)

