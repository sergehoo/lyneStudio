"""Erreurs au format application/problem+json (RFC 9457), avec un `code` stable."""
from django.conf import settings
from django.core.exceptions import PermissionDenied
from django.http import Http404
from rest_framework import exceptions, status
from rest_framework.response import Response
from rest_framework.views import exception_handler as drf_exception_handler

PROBLEM_CONTENT_TYPE = "application/problem+json"


class Problem(Exception):
    """Erreur métier renvoyée telle quelle au client.

    Lever un Problem n'annule PAS ce que la requête a déjà écrit : une vue le
    lève donc avant toute écriture, ou après des écritures qu'elle veut
    garder (trace d'audit d'un refus, suppression d'un contenu invalide).
    """

    def __init__(self, status_code: int, code: str, title: str, detail: str = "", **extra):
        super().__init__(detail or title)
        self.status_code = status_code
        self.code = code
        self.title = title
        self.detail = detail
        self.extra = extra


def problem_body(request, status_code: int, code: str, title: str, detail: str = "", **extra) -> dict:
    body = {
        "type": settings.LYNE_PROBLEM_BASE + code.replace("_", "-"),
        "title": title,
        "status": status_code,
        "detail": detail,
        "instance": request.path if request is not None else "",
        "code": code,
    }
    body.update(extra)
    return body


def problem_response(request, status_code: int, code: str, title: str, detail: str = "", headers=None, **extra) -> Response:
    response = Response(problem_body(request, status_code, code, title, detail, **extra), status=status_code,
                        content_type=PROBLEM_CONTENT_TYPE, headers=headers)
    return response


_TITLES = {
    400: ("bad_request", "Requête invalide"),
    401: ("not_authenticated", "Authentification requise"),
    403: ("permission_denied", "Accès refusé"),
    404: ("not_found", "Ressource introuvable"),
    405: ("method_not_allowed", "Méthode non permise"),
    406: ("not_acceptable", "Format de réponse non disponible"),
    415: ("unsupported_media_type", "Type de contenu non pris en charge"),
    429: ("rate_limited", "Trop de requêtes"),
}


def exception_handler(exc, context):
    request = context.get("request")

    if isinstance(exc, Problem):
        return problem_response(request, exc.status_code, exc.code, exc.title, exc.detail, **exc.extra)

    if isinstance(exc, Http404):
        exc = exceptions.NotFound()
    elif isinstance(exc, PermissionDenied):
        exc = exceptions.PermissionDenied()

    response = drf_exception_handler(exc, context)
    if response is None:
        return None  # erreur inattendue : Django répond 500 sans détail

    if isinstance(exc, exceptions.ValidationError):
        return problem_response(request, status.HTTP_400_BAD_REQUEST, "validation_error", "Données invalides",
                                "Certains champs sont manquants ou invalides.", errors=response.data)

    # Un compte non connecté reçoit 401, pas 403, quel que soit le mode d'authentification.
    if isinstance(exc, (exceptions.NotAuthenticated, exceptions.AuthenticationFailed)):
        response.status_code = status.HTTP_401_UNAUTHORIZED

    code, title = _TITLES.get(response.status_code, ("error", "Erreur"))
    detail = response.data.get("detail", "") if isinstance(response.data, dict) else ""
    headers = {key: value for key, value in response.items() if key.lower() in ("retry-after", "www-authenticate", "allow")}
    return problem_response(request, response.status_code, code, title, str(detail), headers=headers)
