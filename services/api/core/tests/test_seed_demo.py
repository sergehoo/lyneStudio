"""Données de démonstration : utilisables en développement, refusées ailleurs."""
import io
import os
from unittest import mock

from django.core.management import call_command
from django.core.management.base import CommandError
from django.test import override_settings

from core.models import AuditEvent, LibraryAsset, Membership, Organization, Show, ShowRevision, StudioInstallation, User

from .base import ApiTestCase

PASSWORD = "mot-de-passe-de-demonstration"


class SeedDemoTests(ApiTestCase):
    def seed(self, **environment):
        output = io.StringIO()
        with mock.patch.dict(os.environ, {"LYNE_DEMO": PASSWORD, **environment}):
            call_command("seed_demo", "--password-env", "LYNE_DEMO", stdout=output)
        return output.getvalue()

    def test_refused_outside_development(self):
        with self.assertRaises(CommandError):
            self.seed()                                   # les essais tournent avec les réglages de production
        self.assertEqual(User.objects.count(), 0)

    @override_settings(DEBUG=True)
    def test_a_short_or_missing_password_is_refused(self):
        with self.assertRaises(CommandError):
            self.seed(LYNE_DEMO="court")
        with mock.patch.dict(os.environ, {}, clear=False):
            os.environ.pop("ABSENTE", None)
            with self.assertRaises(CommandError):
                call_command("seed_demo", "--password-env", "ABSENTE")
        self.assertEqual(Organization.objects.count(), 0)

    @override_settings(DEBUG=True)
    def test_demo_data_is_complete_and_usable(self):
        output = self.seed()
        self.assertNotIn(PASSWORD, output)                # le mot de passe n'est jamais affiché
        organization = Organization.objects.get(slug="demonstration")
        roles = dict(Membership.objects.filter(organization=organization, user__isnull=False).values_list("user__email", "role"))
        self.assertEqual(roles, {"proprietaire@demo.exemple": "owner", "admin@demo.exemple": "admin", "editeur@demo.exemple": "editor",
                                 "operateur@demo.exemple": "operator", "lecteur@demo.exemple": "viewer"})
        self.assertEqual(Show.objects.filter(organization=organization).count(), 3)
        noel = Show.objects.get(organization=organization, title__startswith="Culte de Noël")
        self.assertEqual(noel.current_revision_number, 3)
        self.assertEqual(ShowRevision.objects.filter(show=noel, author_installation__isnull=False).count(), 2)
        self.assertEqual(StudioInstallation.objects.filter(organization=organization).count(), 3)
        self.assertEqual(StudioInstallation.objects.filter(organization=organization, revoked_at__isnull=False).count(), 1)
        asset = LibraryAsset.objects.get(organization=organization)
        self.assertEqual((asset.status, asset.mime, len(asset.sha256)), ("ready", "image/png", 64))
        self.assertTrue(AuditEvent.objects.filter(organization=organization, action="sync.applied").exists())

        # Les comptes se connectent vraiment, et chacun voit selon son rôle.
        self.client.get("/api/v1/auth/csrf")
        token = self.client.cookies["csrftoken"].value
        self.client.handler.enforce_csrf_checks = True
        login = self.client.post("/api/v1/auth/login", {"email": "lecteur@demo.exemple", "password": PASSWORD}, format="json",
                                 HTTP_X_CSRFTOKEN=token, HTTP_ORIGIN="https://testserver")
        self.assertEqual(login.status_code, 200, login.content)
        shows = self.client.get(f"/api/v1/organizations/{organization.id}/shows")
        self.assertEqual(len(shows.json()["results"]), 3)
        self.assertProblem(self.client.get(f"/api/v1/organizations/{organization.id}/members"), 403, "permission_denied")
        # L'autre organisation de la démonstration reste invisible.
        other = Organization.objects.get(slug="autre-demonstration")
        self.assertProblem(self.client.get(f"/api/v1/organizations/{other.id}/shows"), 404, "not_found")

        # Une seconde exécution ne double rien.
        with self.assertRaises(CommandError):
            self.seed()
        self.assertEqual(Organization.objects.count(), 2)
