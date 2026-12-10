"""Point d'entrée WSGI de l'API Lyne."""
import os

from django.core.wsgi import get_wsgi_application

os.environ.setdefault("DJANGO_SETTINGS_MODULE", "lyne_api.settings")
application = get_wsgi_application()
