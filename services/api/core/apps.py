from django.apps import AppConfig


class CoreConfig(AppConfig):
    name = "core"
    verbose_name = "Lyne Admin"

    def ready(self):
        from . import schema  # noqa: F401 — enregistre la description de l'authentification des postes
