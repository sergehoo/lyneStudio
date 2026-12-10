"""Session, cookies, CSRF et format des erreurs."""
from django.core.cache import cache
from rest_framework.test import APIClient

from core.models import AuditEvent, Membership

from .base import PASSWORD, PROBLEM, ApiTestCase, SecureClient


class SessionTests(ApiTestCase):
    def setUp(self):
        cache.clear()
        self.alice = self.user("alice@exemple.org", "Alice")

    def test_unauthenticated_requests_get_a_problem_document(self):
        for path in ("/api/v1/me", "/api/v1/organizations"):
            body = self.assertProblem(self.client.get(path), 401, "not_authenticated")
            self.assertTrue(body["type"].endswith("/problems/not-authenticated"))
            self.assertEqual(body["instance"], path)

    def test_plain_http_is_redirected_to_https(self):
        response = APIClient().get("/api/v1/me")  # sans HTTPS
        self.assertEqual(response.status_code, 301)
        self.assertTrue(response["Location"].startswith("https://"))

    def test_login_requires_csrf_token_and_sets_hardened_cookies(self):
        client = SecureClient(enforce_csrf_checks=True)
        credentials = {"email": "Alice@Exemple.org ", "password": PASSWORD}
        origin = {"HTTP_ORIGIN": "https://testserver"}  # un navigateur l'envoie toujours avec une écriture

        # Sans jeton anti-CSRF : refusé, même avec le bon mot de passe.
        self.assertProblem(client.post("/api/v1/auth/login", credentials, format="json", **origin), 403, "csrf_failed")

        token = client.get("/api/v1/auth/csrf").json()["csrf_token"]
        # Bon jeton, mais requête venue d'un autre site : refusée.
        foreign = client.post("/api/v1/auth/login", credentials, format="json", HTTP_X_CSRFTOKEN=token, HTTP_ORIGIN="https://site-tiers.example")
        self.assertProblem(foreign, 403, "csrf_failed")
        self.assertNotIn("sessionid", foreign.cookies)

        response = client.post("/api/v1/auth/login", credentials, format="json", HTTP_X_CSRFTOKEN=token, **origin)
        self.assertEqual(response.status_code, 200, response.content)
        self.assertEqual(response.json()["email"], "alice@exemple.org")  # adresse normalisée
        self.assertNotIn("token", response.content.decode().lower())  # la session est un cookie, pas un jeton renvoyé
        self.assertNotIn("password", response.content.decode().lower())

        session = response.cookies["sessionid"]
        self.assertTrue(session["secure"])
        self.assertTrue(session["httponly"])
        self.assertEqual(session["samesite"], "Lax")
        self.assertTrue(client.cookies["csrftoken"]["secure"])

        self.assertEqual(client.get("/api/v1/me").json()["user"]["email"], "alice@exemple.org")

        # Une écriture authentifiée sans jeton anti-CSRF est refusée.
        self.assertEqual(client.post("/api/v1/auth/logout", **origin).status_code, 403)
        token = client.cookies["csrftoken"].value
        self.assertEqual(client.post("/api/v1/auth/logout", HTTP_X_CSRFTOKEN=token, **origin).status_code, 204)
        self.assertEqual(client.get("/api/v1/me").status_code, 401)

    def test_wrong_password_and_unknown_account_get_the_same_answer(self):
        wrong = self.client.post("/api/v1/auth/login", {"email": "alice@exemple.org", "password": "mauvais"}, format="json")
        unknown = self.client.post("/api/v1/auth/login", {"email": "personne@exemple.org", "password": "mauvais"}, format="json")
        self.assertProblem(wrong, 401, "invalid_credentials")
        self.assertProblem(unknown, 401, "invalid_credentials")
        self.assertEqual(wrong.json()["detail"], unknown.json()["detail"])
        # Les essais refusés sont consignés, sans le mot de passe ni l'adresse.
        refused = AuditEvent.objects.filter(action="auth.login", outcome="refused")
        self.assertEqual(refused.count(), 2)
        self.assertEqual([event.metadata for event in refused], [{}, {}])

    def test_login_attempts_are_rate_limited(self):
        statuses = [
            self.client.post("/api/v1/auth/login", {"email": "alice@exemple.org", "password": "mauvais"}, format="json").status_code
            for _ in range(12)
        ]
        self.assertEqual(statuses[:10], [401] * 10)
        self.assertEqual(statuses[10:], [429, 429])
        limited = self.client.post("/api/v1/auth/login", {"email": "alice@exemple.org", "password": PASSWORD}, format="json")
        self.assertProblem(limited, 429, "rate_limited")
        self.assertIn("Retry-After", limited)

    def test_me_lists_organizations_with_role_and_permissions(self):
        church = self.organization("Église du Centre", self.alice)
        other = self.organization("Autre assemblée", self.user("bob@exemple.org"))
        self.member(other, self.alice, Membership.Role.VIEWER)
        suspended = self.organization("Ancienne", self.user("carol@exemple.org"))
        self.member(suspended, self.alice, Membership.Role.ADMIN, Membership.Status.SUSPENDED)

        self.login(self.alice)
        body = self.client.get("/api/v1/me").json()
        by_name = {entry["name"]: entry for entry in body["organizations"]}
        self.assertEqual(set(by_name), {"Église du Centre", "Autre assemblée"})  # l'adhésion suspendue ne donne rien
        self.assertEqual(by_name["Église du Centre"]["role"], "owner")
        self.assertEqual(by_name["Église du Centre"]["organization_id"], str(church.id))
        self.assertIn("members.manage", by_name["Église du Centre"]["permissions"])
        self.assertEqual(by_name["Autre assemblée"]["permissions"], ["assets.read", "org.settings.read", "shows.read"])

    def test_unknown_addresses_and_methods_answer_with_problems(self):
        self.login(self.alice)
        self.assertProblem(self.client.get("/api/v1/inconnu"), 404, "not_found")
        self.assertProblem(self.client.delete("/api/v1/me"), 405, "method_not_allowed")
        response = self.client.post("/api/v1/organizations", "pas du json", content_type="application/json")
        self.assertEqual(response.status_code, 400)
        self.assertEqual(response["Content-Type"].split(";")[0], PROBLEM)
        invalid = self.client.post("/api/v1/organizations", {"name": ""}, format="json")
        body = self.assertProblem(invalid, 400, "validation_error")
        self.assertIn("name", body["errors"])
