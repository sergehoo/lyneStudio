"""Partage de ressources entre origines, limité aux origines Lyne Admin déclarées.

Aucun joker : une origine absente de LYNE_ADMIN_ORIGINS ne reçoit aucun
en-tête d'autorisation, et le navigateur bloque donc sa lecture.
"""
from django.conf import settings
from django.http import HttpResponse, JsonResponse

ALLOWED_HEADERS = "Content-Type, X-CSRFToken, If-Match, Idempotency-Key"
ALLOWED_METHODS = "GET, POST, PATCH, PUT, DELETE, OPTIONS"
EXPOSED_HEADERS = "ETag, Location"


class AdminOriginsMiddleware:
    def __init__(self, get_response):
        self.get_response = get_response

    def __call__(self, request):
        origin = request.headers.get("Origin", "")
        allowed = bool(origin) and origin in settings.LYNE_ADMIN_ORIGINS

        if request.method == "OPTIONS" and "Access-Control-Request-Method" in request.headers:
            response = HttpResponse(status=204)
        else:
            response = self.get_response(request)

        if allowed:
            response["Access-Control-Allow-Origin"] = origin
            response["Access-Control-Allow-Credentials"] = "true"
            response["Access-Control-Allow-Headers"] = ALLOWED_HEADERS
            response["Access-Control-Allow-Methods"] = ALLOWED_METHODS
            response["Access-Control-Expose-Headers"] = EXPOSED_HEADERS
            response["Vary"] = "Origin"
        return response


class BodyLimitMiddleware:
    """Refuse d'emblée un corps de requête plus gros que la limite, avant de le lire.

    Le contenu des médias fait exception : il est lu en flux, sous sa propre
    limite (taille annoncée, LYNE_UPLOAD_MAX_BYTES).
    """

    STREAMED_PREFIX = "/api/v1/uploads/"

    def __init__(self, get_response):
        self.get_response = get_response

    def __call__(self, request):
        if not request.path.startswith(self.STREAMED_PREFIX):
            try:
                length = int(request.META.get("CONTENT_LENGTH") or 0)
            except ValueError:
                length = 0
            limit = settings.DATA_UPLOAD_MAX_MEMORY_SIZE
            if length > limit:
                from .problems import PROBLEM_CONTENT_TYPE, problem_body

                body = problem_body(request, 413, "request_too_large", "Requête trop volumineuse",
                                    "Le corps de la requête dépasse la taille admise ; envoyez des lots plus petits.",
                                    max_bytes=limit)
                return JsonResponse(body, status=413, content_type=PROBLEM_CONTENT_TYPE)
        return self.get_response(request)
