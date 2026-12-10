"""Authentification des postes Lyne Studio par requête signée.

Le poste ne détient aucun secret partagé avec le serveur : il signe chaque
requête avec la clé privée de son installation, dont le serveur ne connaît
que la clé publique. En-têtes attendus :

    X-Lyne-Installation : identifiant du poste inscrit
    X-Lyne-Timestamp    : date UTC ISO 8601 de la requête
    X-Lyne-Nonce        : aléa à usage unique (16 à 64 caractères base64url)
    X-Lyne-Signature    : signature ECDSA P-256 / SHA-256, r ‖ s en base64url

Message signé (lignes séparées par « \\n ») :

    lyne-sync-v1
    <identifiant du poste>
    <MÉTHODE>
    <chemin avec sa chaîne de requête>
    <X-Lyne-Timestamp>
    <X-Lyne-Nonce>
    <SHA-256 hexadécimal du corps>

Une requête ne peut pas être rejouée (aléa mémorisé), ni altérée (méthode,
chemin et corps sont signés), ni présentée longtemps après (cinq minutes).
"""
import hashlib
import re
import uuid
from datetime import datetime, timedelta, timezone as datetime_timezone

from django.db import IntegrityError, transaction
from django.utils import timezone
from rest_framework.authentication import BaseAuthentication

from . import signatures
from .models import StudioInstallation, SyncNonce
from .problems import Problem

MAX_SKEW = timedelta(minutes=5)
NONCE = re.compile(r"^[A-Za-z0-9_-]{16,64}$")


def signed_message(installation_id: str, method: str, path: str, timestamp: str, nonce: str, body: bytes) -> bytes:
    return "\n".join(["lyne-sync-v1", installation_id, method.upper(), path, timestamp, nonce, hashlib.sha256(body).hexdigest()]).encode("utf-8")


def _refuse(code: str, detail: str) -> Problem:
    return Problem(401, code, "Poste non authentifié", detail)


class InstallationSignatureAuthentication(BaseAuthentication):
    def authenticate_header(self, request):
        return "LyneSignature"

    def authenticate(self, request):
        installation_id = request.headers.get("X-Lyne-Installation", "")
        timestamp = request.headers.get("X-Lyne-Timestamp", "")
        nonce = request.headers.get("X-Lyne-Nonce", "")
        signature = request.headers.get("X-Lyne-Signature", "")
        generic = _refuse("installation_not_authenticated", "Signature de poste absente ou invalide.")
        if not (installation_id and timestamp and nonce and signature):
            raise generic
        try:
            installation = StudioInstallation.objects.select_related("organization").filter(pk=uuid.UUID(installation_id)).first()
        except ValueError:
            raise generic from None
        if installation is None or not NONCE.match(nonce):
            raise generic

        message = signed_message(str(installation.id), request.method, request.get_full_path(), timestamp, nonce, request.body)
        if not signatures.verify(installation.public_key, message, signature):
            raise generic

        # À partir d'ici, le demandeur détient bien la clé du poste.
        if installation.is_revoked:
            raise _refuse("installation_revoked", "Ce poste a été révoqué par son organisation.")
        try:
            sent_at = datetime.fromisoformat(timestamp.replace("Z", "+00:00"))
            if sent_at.tzinfo is None:
                sent_at = sent_at.replace(tzinfo=datetime_timezone.utc)
        except ValueError:
            raise generic from None
        if abs(timezone.now() - sent_at) > MAX_SKEW:
            raise _refuse("clock_skew", "L'horloge du poste s'écarte de plus de cinq minutes de celle du serveur.")

        try:
            with transaction.atomic():
                SyncNonce.objects.create(installation=installation, nonce=nonce)
        except IntegrityError:
            raise _refuse("replayed_request", "Cette requête a déjà été présentée.") from None
        SyncNonce.objects.filter(created_at__lt=timezone.now() - 3 * MAX_SKEW).delete()

        StudioInstallation.objects.filter(pk=installation.pk).update(last_sync_at=timezone.now())
        return installation, None
