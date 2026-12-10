"""Racine des adresses : toute l'API est versionnée sous /api/v1/."""
from django.urls import include, path

from core import views

urlpatterns = [
    path("api/v1/", include("core.urls")),
]

handler404 = views.not_found
handler500 = views.server_error
