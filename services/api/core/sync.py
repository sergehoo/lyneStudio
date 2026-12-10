"""Synchronisation des postes Lyne Studio (hors ligne d'abord).

Le poste met ses opérations en file et les rejoue avec un identifiant stable.
Le serveur répond pour chacune : applied, duplicate, conflict ou rejected. Un
conflit n'écrase rien : le poste garde son contenu local et la révision
courante lui est indiquée.
"""
from datetime import timedelta

from django.conf import settings
from django.db import IntegrityError, transaction
from django.db.models import Q
from django.http import FileResponse
from django.utils import timezone
from drf_spectacular.types import OpenApiTypes
from drf_spectacular.utils import OpenApiParameter, OpenApiResponse, extend_schema, inline_serializer
from rest_framework import serializers as drf_serializers
from rest_framework.response import Response
from rest_framework.views import APIView

from . import audit, locks
from .idempotency import idempotent
from .installation_auth import InstallationSignatureAuthentication
from .models import ChangeLogEntry, LibraryAsset, Show, ShowRevision, SyncOperation, UploadIntent, checksum_of
from .problems import PROBLEM_CONTENT_TYPE, Problem, problem_body
from .serializers import AssetSerializer, SyncAssetAnnounceSerializer, SyncBatchSerializer, UploadIntentSerializer
from .storage import storage
from .views import IDEMPOTENCY_HEADER, PROBLEM, complete_asset, publish_revision, upload_url

SIGNATURE_HEADERS = [
    OpenApiParameter(name, str, OpenApiParameter.HEADER, required=True, description=description)
    for name, description in (
        ("X-Lyne-Installation", "Identifiant du poste inscrit."),
        ("X-Lyne-Timestamp", "Date UTC ISO 8601 de la requête."),
        ("X-Lyne-Nonce", "Aléa à usage unique."),
        ("X-Lyne-Signature", "Signature ECDSA P-256 de la requête par la clé du poste."),
    )
]


class InstallationView(APIView):
    """Point d'entrée réservé aux postes inscrits : pas de session, pas de cookie."""

    authentication_classes = [InstallationSignatureAuthentication]
    permission_classes: list = []

    def organization(self, request, org_id):
        installation = request.user
        # Un poste ne synchronise que son organisation : toute autre répond comme si elle n'existait pas.
        if installation.organization_id != org_id:
            raise Problem(404, "not_found", "Ressource introuvable", "Cette organisation n'existe pas ou ne vous est pas accessible.")
        return installation.organization


class SyncChangesView(InstallationView):
    @extend_schema(
        parameters=[*SIGNATURE_HEADERS, OpenApiParameter("cursor", int, description="Dernier numéro reçu (0 pour tout)."),
                    OpenApiParameter("limit", int)],
        responses={200: inline_serializer("SyncChanges", {
            "changes": drf_serializers.ListField(child=drf_serializers.DictField()),
            "next_cursor": drf_serializers.IntegerField(),
            "has_more": drf_serializers.BooleanField(),
        }), 401: PROBLEM},
        description="Changements de l'organisation depuis un curseur, dans l'ordre. Pour un service, la révision "
                    "concernée est jointe (titre, empreinte, manifeste).")
    def get(self, request, org_id):
        organization = self.organization(request, org_id)
        try:
            cursor = max(0, int(request.query_params.get("cursor", 0)))
            limit = max(1, min(int(request.query_params.get("limit", 50)), 100))
        except ValueError as error:
            raise Problem(400, "validation_error", "Données invalides", "Curseur ou limite invalide.") from error

        entries = list(ChangeLogEntry.objects.filter(organization=organization, id__gt=cursor).order_by("id")[: limit + 1])
        has_more = len(entries) > limit
        entries = entries[:limit]

        wanted = Q()
        for entry in entries:
            if entry.resource_type == "show" and entry.revision > 0:
                wanted |= Q(show_id=entry.resource_id, number=entry.revision)
        revisions = {}
        if wanted:
            found = ShowRevision.objects.select_related("show").filter(wanted, show__organization=organization)
            revisions = {(revision.show_id, revision.number): revision for revision in found}
        changes = []
        for entry in entries:
            change = {"seq": entry.id, "resource": entry.resource_type, "resource_id": str(entry.resource_id),
                      "revision": entry.revision, "change": entry.change, "at": entry.created_at.isoformat().replace("+00:00", "Z")}
            revision = revisions.get((entry.resource_id, entry.revision)) if entry.resource_type == "show" else None
            if revision is not None:
                change.update(title=revision.show.title, checksum=revision.checksum, manifest=revision.manifest)
            changes.append(change)
        return Response({"changes": changes, "next_cursor": entries[-1].id if entries else cursor, "has_more": has_more})


class SyncOperationsView(InstallationView):
    @extend_schema(
        parameters=[IDEMPOTENCY_HEADER, *SIGNATURE_HEADERS], request=SyncBatchSerializer,
        responses={
            200: inline_serializer("SyncResults", {"results": drf_serializers.ListField(child=drf_serializers.DictField())}),
            409: OpenApiResponse(description="Au moins une opération est en conflit : `results` détaille chaque opération ; rien n'est écrasé."),
            401: PROBLEM,
        },
        description="Lot d'opérations idempotentes. Chaque opération reçoit `applied`, `duplicate`, `conflict` ou `rejected`. "
                    "Si l'une est en conflit, la réponse est un 409 qui indique la révision courante ; le poste conserve son contenu local.")
    @idempotent
    def post(self, request, org_id):
        organization = self.organization(request, org_id)
        installation = request.user
        batch = SyncBatchSerializer(data=request.data)
        batch.is_valid(raise_exception=True)

        # Les écritures d'une organisation passent une à une : le fil des changements reste ordonné,
        # et la même opération présentée deux fois en même temps n'est appliquée qu'une fois.
        locks.hold_changes(organization)
        results = [self._apply(organization, installation, operation) for operation in batch.validated_data["operations"]]
        # Un conflit déjà signalé reste un conflit quand l'opération est représentée : jamais un 200.
        conflict = next((result for result in results if "conflict" in (result["result"], result.get("original_result"))), None)
        if conflict is None:
            return Response({"results": results})
        body = problem_body(request, 409, "revision_conflict", "La révision du service a changé",
                            "Conservez vos changements locaux puis choisissez comment les fusionner.",
                            current_revision=conflict["current_revision"], submitted_base_revision=conflict["submitted_base_revision"],
                            results=results)
        return Response(body, status=409, content_type=PROBLEM_CONTENT_TYPE)

    def _apply(self, organization, installation, operation) -> dict:
        operation_id = operation["id"]
        outcome = {"id": str(operation_id), "resource_id": str(operation["resource_id"])}

        known = SyncOperation.objects.filter(organization=organization, operation_id=operation_id).first()
        if known is not None:
            same = (known.installation_id == installation.id and known.checksum == operation["checksum"]
                    and known.resource_id == operation["resource_id"] and known.action == operation["action"]
                    and known.base_revision == operation["base_revision"])
            if not same:
                return {**outcome, "result": "rejected", "code": "operation_id_reused",
                        "detail": "Cet identifiant d'opération a déjà servi pour une autre opération."}
            # Déjà traitée : on rend son issue d'origine, sans rien rejouer.
            detail = dict(known.detail)
            if known.result == SyncOperation.Result.CONFLICT:
                detail.update(self._current(organization, known.resource_id))  # la révision a pu avancer depuis
            return {**outcome, **detail, "result": "duplicate", "original_result": known.result}

        if checksum_of(operation["manifest"]) != operation["checksum"]:
            return self._record(organization, installation, operation, outcome, "rejected", code="checksum_mismatch",
                                detail="L'empreinte ne correspond pas au manifeste envoyé.")
        try:
            with transaction.atomic():
                detail = self._publish(organization, installation, operation)
        except Problem as problem:
            if problem.code == "revision_conflict":
                audit.record("sync.conflict", organization=organization, actor=installation, resource_type="show",
                             resource_id=operation["resource_id"], outcome="conflict", base_revision=operation["base_revision"],
                             current_revision=problem.extra["current_revision"])
                return self._record(organization, installation, operation, outcome, "conflict",
                                    current_revision=problem.extra["current_revision"],
                                    submitted_base_revision=problem.extra["submitted_base_revision"],
                                    current_checksum=problem.extra["current_checksum"])
            return self._record(organization, installation, operation, outcome, "rejected", code=problem.code, detail=problem.detail)
        audit.record("sync.applied", organization=organization, actor=installation, resource_type="show",
                     resource_id=operation["resource_id"], revision=detail["revision"])
        return self._record(organization, installation, operation, outcome, "applied", **detail)

    def _publish(self, organization, installation, operation) -> dict:
        show_id = operation["resource_id"]
        if operation["action"] == "create":
            if operation["base_revision"] != 0:
                raise Problem(400, "bad_base_revision", "Base invalide", "Une création part de la révision 0.")
            try:
                with transaction.atomic():
                    show = Show.objects.create(id=show_id, organization=organization, title=operation.get("title") or "Sans titre")
            except IntegrityError:
                existing = Show.objects.select_for_update().filter(pk=show_id, organization=organization).first()
                if existing is None:
                    raise Problem(409, "identifier_unavailable", "Identifiant indisponible", "Cet identifiant ne peut pas être utilisé.") from None
                show = existing  # déjà créé ailleurs : la base 0 n'est plus courante → conflit ci-dessous
            revision = publish_revision(show, operation["manifest"], 0, installation=installation, title=operation.get("title"))
            return {"revision": revision.number, "checksum": revision.checksum}

        show = Show.objects.select_for_update().filter(pk=show_id, organization=organization).first()
        if show is None:
            raise Problem(404, "not_found", "Ressource introuvable", "Ce service n'existe pas dans cette organisation.")
        revision = publish_revision(show, operation["manifest"], operation["base_revision"], installation=installation,
                                    title=operation.get("title"))
        return {"revision": revision.number, "checksum": revision.checksum}

    @staticmethod
    def _current(organization, show_id) -> dict:
        show = Show.objects.filter(pk=show_id, organization=organization).first()
        if show is None:
            return {}
        current = show.revisions.filter(number=show.current_revision_number).first()
        return {"current_revision": show.current_revision_number, "current_checksum": current.checksum if current else None}

    def _record(self, organization, installation, operation, outcome, result, **detail) -> dict:
        SyncOperation.objects.create(operation_id=operation["id"], installation=installation, organization=organization,
                                     resource_type=operation["resource"], resource_id=operation["resource_id"],
                                     action=operation["action"], base_revision=operation["base_revision"],
                                     checksum=operation["checksum"], result=result, detail=detail)
        return {**outcome, **detail, "result": result}



# --- Médias des postes -------------------------------------------------------------------------------
#
# Un média garde le même identifiant sur tous les postes : c'est celui que les
# services citent. Son contenu, une fois disponible, ne change plus — comme une
# révision publiée. Un poste dépose le fichier (annonce, envoi à une adresse
# temporaire signée, vérification), les autres le reprennent tel quel.

ASSET_HEADERS = SIGNATURE_HEADERS


def _asset_of(organization, asset_id, *, lock: bool = False) -> LibraryAsset:
    queryset = LibraryAsset.objects.select_for_update() if lock else LibraryAsset.objects
    asset = queryset.filter(pk=asset_id, organization=organization).first()
    if asset is None:
        raise Problem(404, "not_found", "Ressource introuvable", "Ce média n'existe pas dans cette organisation.")
    return asset


class SyncAssetAnnounceView(InstallationView):
    @extend_schema(
        parameters=ASSET_HEADERS, request=SyncAssetAnnounceSerializer,
        responses={
            200: inline_serializer("SyncAssetPresent", {"status": drf_serializers.CharField(), "asset": AssetSerializer()}),
            201: inline_serializer("SyncAssetUpload", {
                "status": drf_serializers.CharField(), "asset": AssetSerializer(), "upload_url": drf_serializers.CharField(),
                "upload_method": drf_serializers.CharField(), "expires_at": drf_serializers.DateTimeField()}),
            409: PROBLEM, 413: PROBLEM,
        },
        description="Un poste annonce un média de sa bibliothèque. Réponse 200 `present` : le serveur a déjà ce contenu, rien à "
                    "envoyer. Réponse 201 `upload` : envoyer le contenu par PUT à l'adresse temporaire, puis appeler « complete ». "
                    "Un média déjà disponible sous un autre contenu est refusé (409 `asset_content_differs`).")
    def post(self, request, org_id):
        organization = self.organization(request, org_id)
        installation = request.user
        data = SyncAssetAnnounceSerializer(data=request.data)
        data.is_valid(raise_exception=True)
        announced = data.validated_data
        if announced["size"] > settings.LYNE_UPLOAD_MAX_BYTES:
            raise Problem(413, "asset_too_large", "Média trop volumineux",
                          f"La taille maximale est de {settings.LYNE_UPLOAD_MAX_BYTES} octets.")

        asset = LibraryAsset.objects.select_for_update().filter(pk=announced["id"]).first()
        if asset is not None and asset.organization_id != organization.id:
            # Pris ailleurs : on ne dit rien de plus, et rien n'est touché.
            raise Problem(409, "identifier_unavailable", "Identifiant indisponible", "Cet identifiant ne peut pas être utilisé.")
        if asset is not None and asset.status == LibraryAsset.Status.READY:
            if asset.sha256 != announced["sha256"] or asset.size != announced["size"]:
                raise Problem(409, "asset_content_differs", "Contenu différent de celui déjà publié",
                              "Ce média est déjà disponible avec un autre contenu : un média publié ne change plus. "
                              "Importez le nouveau fichier comme un nouveau média.",
                              current_sha256=asset.sha256, current_size=asset.size)
            return Response({"status": "present", "asset": AssetSerializer(asset).data})

        if asset is None:
            try:
                with transaction.atomic():
                    asset = LibraryAsset.objects.create(
                        id=announced["id"], organization=organization, created_by_installation=installation, kind=announced["kind"],
                        name=announced["name"], mime=announced["mime"], size=announced["size"], sha256=announced["sha256"],
                        provenance=announced.get("provenance", {}))
            except IntegrityError:
                raise Problem(409, "identifier_unavailable", "Identifiant indisponible", "Cet identifiant ne peut pas être utilisé.") from None
            asset.storage_key = f"{organization.id}/{asset.id}"
            asset.save(update_fields=["storage_key"])
        else:
            # Annoncé mais jamais achevé : l'annonce est reprise à neuf, l'ancien contenu partiel est écarté.
            storage().delete(asset.storage_key)
            UploadIntent.objects.filter(asset=asset).delete()
            for field in ("kind", "name", "mime", "size", "sha256"):
                setattr(asset, field, announced[field])
            asset.provenance = announced.get("provenance", {})
            asset.created_by_installation = installation
            asset.save()

        intent = UploadIntent.objects.create(asset=asset, expires_at=timezone.now() + timedelta(seconds=settings.LYNE_UPLOAD_URL_SECONDS))
        audit.record("asset.upload_started", organization=organization, actor=installation, resource_type="asset",
                     resource_id=asset.id, size=asset.size, mime=asset.mime)
        body = UploadIntentSerializer({"asset": asset, "upload_url": upload_url(request, intent), "upload_method": "PUT",
                                       "expires_at": intent.expires_at}).data
        return Response({"status": "upload", **body}, status=201)


class SyncAssetCompleteView(InstallationView):
    @extend_schema(parameters=ASSET_HEADERS, request=None, responses={200: AssetSerializer, 422: PROBLEM},
                   description="Vérifie la taille et l'empreinte du contenu déposé par le poste, puis rend le média disponible.")
    def post(self, request, org_id, asset_id):
        organization = self.organization(request, org_id)
        locks.hold_changes(organization)
        asset = _asset_of(organization, asset_id, lock=True)
        return Response(AssetSerializer(complete_asset(asset, request.user)).data)


class SyncAssetDetailView(InstallationView):
    @extend_schema(parameters=ASSET_HEADERS, responses={200: AssetSerializer, 404: PROBLEM, 409: PROBLEM},
                   description="Fiche d'un média disponible : nom, type, taille, empreinte. 409 `asset_not_ready` tant que le poste "
                               "d'origine n'a pas fini de le déposer.")
    def get(self, request, org_id, asset_id):
        asset = _asset_of(self.organization(request, org_id), asset_id)
        if asset.status != LibraryAsset.Status.READY:
            raise Problem(409, "asset_not_ready", "Média pas encore disponible", "Ce média a été annoncé mais son contenu n'est pas encore arrivé.")
        return Response(AssetSerializer(asset).data)


class SyncAssetContentView(InstallationView):
    @extend_schema(parameters=ASSET_HEADERS, responses={(200, "application/octet-stream"): OpenApiTypes.BINARY, 404: PROBLEM, 409: PROBLEM},
                   description="Contenu d'un média disponible, envoyé en flux. L'en-tête X-Lyne-Sha256 porte son empreinte, que le "
                               "poste vérifie après réception.")
    def get(self, request, org_id, asset_id):
        organization = self.organization(request, org_id)
        asset = _asset_of(organization, asset_id)
        if asset.status != LibraryAsset.Status.READY:
            raise Problem(409, "asset_not_ready", "Média pas encore disponible", "Ce média a été annoncé mais son contenu n'est pas encore arrivé.")
        handle = storage().open_read(asset.storage_key)
        if handle is None:
            audit.record("asset.content_missing", organization=organization, actor=request.user, resource_type="asset",
                         resource_id=asset.id, outcome="failed")
            raise Problem(404, "asset_content_missing", "Contenu introuvable", "Le contenu de ce média est introuvable sur le serveur.")
        response = FileResponse(handle, content_type=asset.mime, as_attachment=True, filename=f"{asset.id}")
        response["Content-Length"] = str(storage().size(asset.storage_key))
        response["X-Lyne-Sha256"] = asset.sha256
        response["X-Content-Type-Options"] = "nosniff"
        return response
