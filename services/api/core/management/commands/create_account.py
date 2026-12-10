"""Crée un compte Lyne Admin. Il n'existe pas d'inscription publique.

    python manage.py create_account personne@exemple.org --name "Prénom Nom"

Le mot de passe est demandé au clavier, jamais passé en argument ni affiché.
"""
import getpass

from django.contrib.auth.password_validation import validate_password
from django.core.exceptions import ValidationError
from django.core.management.base import BaseCommand, CommandError

from core.models import User, UserManager


class Command(BaseCommand):
    help = "Crée un compte Lyne Admin (mot de passe demandé au clavier)."

    def add_arguments(self, parser):
        parser.add_argument("email")
        parser.add_argument("--name", default="")

    def handle(self, *args, **options):
        email = UserManager.normalize(options["email"])
        if User.objects.filter(email=email).exists():
            raise CommandError("Un compte existe déjà pour cette adresse.")
        password = getpass.getpass("Mot de passe : ")
        if password != getpass.getpass("Confirmation : "):
            raise CommandError("Les deux saisies diffèrent.")
        user = User(email=email, display_name=options["name"])
        try:
            validate_password(password, user)
        except ValidationError as error:
            raise CommandError(" ".join(error.messages)) from error
        user.set_password(password)
        user.save()
        self.stdout.write(self.style.SUCCESS(f"Compte créé : {email}"))
