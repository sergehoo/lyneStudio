"""En-tête Idempotency-Key : une requête rejouée reçoit la réponse d'origine."""
import hashlib
from functools import wraps

from django.db import IntegrityError, transaction
from rest_framework.response import Response

from . import locks
from .models import IdempotencyRecord, StudioInstallation, canonical_json
from .problems import PROBLEM_CONTENT_TYPE, Problem


def actor_label(request) -> str:
    actor = request.user
    kind = "installation" if isinstance(actor, StudioInstallation) else "user"
    return f"{kind}:{actor.pk}"


def idempotent(view_method):
    """Exige Idempotency-Key ; rejoue la réponse d'origine pour une requête identique."""

    @wraps(view_method)
    def wrapper(self, request, *args, **kwargs):
        key = request.headers.get("Idempotency-Key", "").strip()
        if not key or len(key) > 128:
            raise Problem(400, "idempotency_key_required", "Clé d'idempotence requise",
                          "Cette opération exige un en-tête Idempotency-Key (128 caractères au plus).")
        request_hash = hashlib.sha256(canonical_json(request.data).encode("utf-8")).hexdigest()
        scope = {"actor": actor_label(request), "method": request.method, "path": request.path, "key": key}

        # Deux envois simultanés de la même requête passent l'un après l'autre :
        # le second trouve la réponse du premier au lieu de refaire le travail.
        locks.hold(locks.IDEMPOTENCY, "\x1f".join(scope.values()))
        known = IdempotencyRecord.objects.filter(**scope).first()
        if known is not None:
            if known.request_hash != request_hash:
                raise Problem(422, "idempotency_key_reused", "Clé d'idempotence déjà utilisée",
                              "Cette clé a déjà servi pour une requête différente.")
            content_type = PROBLEM_CONTENT_TYPE if known.status_code >= 400 else None
            return Response(known.body, status=known.status_code, headers={"Idempotent-Replay": "true"}, content_type=content_type)

        response = view_method(self, request, *args, **kwargs)
        if response.status_code < 500:
            try:
                with transaction.atomic():
                    IdempotencyRecord.objects.create(request_hash=request_hash, status_code=response.status_code,
                                                     body=response.data, **scope)
            except IntegrityError:
                pass  # une requête concurrente identique vient d'enregistrer sa réponse
        return response

    return wrapper
