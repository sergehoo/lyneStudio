"""Réglages de l'API Lyne Admin (Django 5.2 LTS).

Tout ce qui dépend de l'hébergement vient de variables d'environnement.
Par défaut, les réglages sont ceux de la production : HTTPS exigé, cookies
sécurisés, aucun hôte accepté. Le développement s'active explicitement avec
LYNE_DEBUG=1.
"""
import os
import secrets
from pathlib import Path

from django.core.exceptions import ImproperlyConfigured

BASE_DIR = Path(__file__).resolve().parent.parent
REPOSITORY_DIR = BASE_DIR.parent.parent


def env_list(name: str) -> list[str]:
    return [item.strip() for item in os.environ.get(name, "").split(",") if item.strip()]


DEBUG = os.environ.get("LYNE_DEBUG") == "1"

# --- Clé secrète -----------------------------------------------------------------
# Jamais dans le dépôt. En développement, une clé est tirée au hasard une fois
# et gardée dans build/ (ignoré par git).
SECRET_KEY = os.environ.get("LYNE_SECRET_KEY", "")
if not SECRET_KEY:
    if not DEBUG and os.environ.get("LYNE_ALLOW_DEV_KEY") != "1":
        raise ImproperlyConfigured("LYNE_SECRET_KEY est obligatoire hors développement.")
    key_file = REPOSITORY_DIR / "build" / "api-dev-secret-key"
    if not key_file.exists():
        key_file.parent.mkdir(parents=True, exist_ok=True)
        key_file.write_text(secrets.token_urlsafe(64))
        key_file.chmod(0o600)
    SECRET_KEY = key_file.read_text().strip()

ALLOWED_HOSTS = env_list("LYNE_ALLOWED_HOSTS") or (["localhost", "127.0.0.1", "testserver"] if DEBUG else [])

INSTALLED_APPS = [
    "django.contrib.auth",
    "django.contrib.contenttypes",
    "django.contrib.sessions",
    "rest_framework",
    "drf_spectacular",
    "core",
]

MIDDLEWARE = [
    "django.middleware.security.SecurityMiddleware",
    "core.middleware.AdminOriginsMiddleware",
    "core.middleware.BodyLimitMiddleware",
    "django.contrib.sessions.middleware.SessionMiddleware",
    "django.middleware.common.CommonMiddleware",
    "django.middleware.csrf.CsrfViewMiddleware",
    "django.contrib.auth.middleware.AuthenticationMiddleware",
]

ROOT_URLCONF = "lyne_api.urls"
WSGI_APPLICATION = "lyne_api.wsgi.application"
AUTH_USER_MODEL = "core.User"
DEFAULT_AUTO_FIELD = "django.db.models.BigAutoField"
APPEND_SLASH = False

# --- Base de données : PostgreSQL ----------------------------------------------------
# Par défaut, la base de développement du dépôt (tools/dev-postgres.sh), jointe
# par une socket Unix. En production, LYNE_DB_* désigne le serveur et son mot de
# passe, fournis par l'hébergement.
DATABASES = {
    "default": {
        "ENGINE": "django.db.backends.postgresql",
        "NAME": os.environ.get("LYNE_DB_NAME", "lyne"),
        "USER": os.environ.get("LYNE_DB_USER", "lyne"),
        "PASSWORD": os.environ.get("LYNE_DB_PASSWORD", ""),
        "HOST": os.environ.get("LYNE_DB_HOST", str(REPOSITORY_DIR / "build" / "pg" / "run")),
        "PORT": os.environ.get("LYNE_DB_PORT", "54329"),
        "ATOMIC_REQUESTS": True,
    }
}

# --- Sécurité web ------------------------------------------------------------------------
SECURE_SSL_REDIRECT = not DEBUG
SECURE_HSTS_SECONDS = 0 if DEBUG else 31536000
SECURE_HSTS_INCLUDE_SUBDOMAINS = not DEBUG
SECURE_CONTENT_TYPE_NOSNIFF = True
SECURE_REFERRER_POLICY = "same-origin"
if os.environ.get("LYNE_BEHIND_PROXY") == "1":
    SECURE_PROXY_SSL_HEADER = ("HTTP_X_FORWARDED_PROTO", "https")

SESSION_COOKIE_SECURE = not DEBUG
SESSION_COOKIE_HTTPONLY = True
SESSION_COOKIE_SAMESITE = "Lax"
SESSION_COOKIE_AGE = 60 * 60 * 12
CSRF_COOKIE_SECURE = not DEBUG
CSRF_COOKIE_SAMESITE = "Lax"
CSRF_FAILURE_VIEW = "core.views.csrf_failure"

# Origines de Lyne Admin autorisées à appeler l'API depuis un navigateur.
# Vide : même origine seulement. Jamais de joker.
LYNE_ADMIN_ORIGINS = env_list("LYNE_ADMIN_ORIGINS")
CSRF_TRUSTED_ORIGINS = LYNE_ADMIN_ORIGINS

AUTH_PASSWORD_VALIDATORS = [
    {"NAME": "django.contrib.auth.password_validation.UserAttributeSimilarityValidator"},
    {"NAME": "django.contrib.auth.password_validation.MinimumLengthValidator", "OPTIONS": {"min_length": 12}},
    {"NAME": "django.contrib.auth.password_validation.CommonPasswordValidator"},
    {"NAME": "django.contrib.auth.password_validation.NumericPasswordValidator"},
]

LANGUAGE_CODE = "fr"
TIME_ZONE = "UTC"
USE_I18N = True
USE_TZ = True

# --- API ---------------------------------------------------------------------------------------
REST_FRAMEWORK = {
    "DEFAULT_AUTHENTICATION_CLASSES": ["rest_framework.authentication.SessionAuthentication"],
    "DEFAULT_PERMISSION_CLASSES": ["rest_framework.permissions.IsAuthenticated"],
    "DEFAULT_RENDERER_CLASSES": ["rest_framework.renderers.JSONRenderer"],
    "DEFAULT_PARSER_CLASSES": ["rest_framework.parsers.JSONParser"],
    "EXCEPTION_HANDLER": "core.problems.exception_handler",
    "DEFAULT_SCHEMA_CLASS": "drf_spectacular.openapi.AutoSchema",
    "DEFAULT_THROTTLE_CLASSES": ["rest_framework.throttling.ScopedRateThrottle"],
    "DEFAULT_THROTTLE_RATES": {"login": "10/min"},
}

SPECTACULAR_SETTINGS = {
    "TITLE": "API Lyne Admin",
    "DESCRIPTION": (
        "Organisations, membres, services, médias et synchronisation des postes Lyne Studio. "
        "Aucun point d'entrée ne pilote le direct : les commandes de régie restent sur l'API locale de Lyne Studio. "
        "Le contenu d'un média est envoyé par PUT à l'adresse temporaire et signée que renvoie « assets/uploads » ; "
        "cette adresse opaque n'est pas décrite ici."
    ),
    "VERSION": "1.0.0",
    "SERVE_INCLUDE_SCHEMA": False,
    "SCHEMA_PATH_PREFIX": "/api/v1",
    "COMPONENT_SPLIT_REQUEST": True,
    "ENUM_NAME_OVERRIDES": {
        "MembershipStatusEnum": "core.enums.MEMBERSHIP_STATUS",
        "MemberRoleEnum": "core.enums.MEMBER_ROLE",
        "ActiveOrSuspendedEnum": "core.enums.ACTIVE_OR_SUSPENDED",
        "ShowStatusEnum": "core.enums.SHOW_STATUS",
        "AssetStatusEnum": "core.enums.ASSET_STATUS",
    },
}

# Base des identifiants de problèmes (RFC 9457). Nom de domaine d'exemple.
LYNE_PROBLEM_BASE = os.environ.get("LYNE_PROBLEM_BASE", "https://api.lyne.example/problems/")

# --- Médias ----------------------------------------------------------------------------------------
# Stockage local derrière une interface (core/storage.py). Un stockage objet
# compatible S3 est prévu, pas encore réalisé.
LYNE_MEDIA_ROOT = Path(os.environ.get("LYNE_MEDIA_ROOT", str(BASE_DIR / "var" / "media")))
LYNE_UPLOAD_MAX_BYTES = int(os.environ.get("LYNE_UPLOAD_MAX_BYTES", str(2 * 1024 * 1024 * 1024)))
LYNE_UPLOAD_URL_SECONDS = 15 * 60
DATA_UPLOAD_MAX_MEMORY_SIZE = 4 * 1024 * 1024  # corps JSON (un manifeste : 1 Mio au plus) ; les médias passent en flux

LOGGING = {
    "version": 1,
    "disable_existing_loggers": False,
    "handlers": {"console": {"class": "logging.StreamHandler"}},
    "root": {"handlers": ["console"], "level": "WARNING"},
}
