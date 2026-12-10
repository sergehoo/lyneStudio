"""Socle des essais de l'API : requêtes en HTTPS, comptes et organisations d'essai."""
import shutil
import tempfile

from django.test import override_settings
from rest_framework.test import APIClient, APITestCase

from core.models import Membership, Organization, User

PROBLEM = "application/problem+json"
PASSWORD = "mot-de-passe-d-essai-7"


class SecureClient(APIClient):
    """Client d'essai qui parle HTTPS, comme l'exige la production."""

    def request(self, **kwargs):
        kwargs["wsgi.url_scheme"] = "https"
        kwargs["SERVER_PORT"] = "443"
        return super().request(**kwargs)


class ApiTestCase(APITestCase):
    client_class = SecureClient

    @classmethod
    def setUpClass(cls):
        super().setUpClass()
        cls._media = tempfile.mkdtemp(prefix="lyne-api-essai-")
        cls._override = override_settings(LYNE_MEDIA_ROOT=cls._media)
        cls._override.enable()

    @classmethod
    def tearDownClass(cls):
        cls._override.disable()
        shutil.rmtree(cls._media, ignore_errors=True)
        super().tearDownClass()

    def user(self, email: str, name: str = "") -> User:
        return User.objects.create_user(email, PASSWORD, display_name=name)

    def organization(self, name: str, owner: User, slug: str | None = None) -> Organization:
        organization = Organization.objects.create(name=name, slug=slug or name.lower().replace(" ", "-"))
        self.member(organization, owner, Membership.Role.OWNER)
        return organization

    def member(self, organization: Organization, user: User, role: str, status: str = Membership.Status.ACTIVE) -> Membership:
        return Membership.objects.create(organization=organization, user=user, role=role, status=status)

    def login(self, user: User) -> None:
        self.client.force_login(user)

    def assertProblem(self, response, status: int, code: str) -> dict:
        self.assertEqual(response.status_code, status, getattr(response, "content", b"")[:300])
        self.assertEqual(response["Content-Type"].split(";")[0], PROBLEM)
        body = response.json()
        self.assertEqual(body["code"], code)
        self.assertEqual(body["status"], status)
        for field in ("type", "title", "detail", "instance"):
            self.assertIn(field, body)
        return body
