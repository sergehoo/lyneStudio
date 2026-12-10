"""Inscription et révocation des postes Lyne Studio."""
from core.models import AuditEvent, Membership, StudioInstallation
from core.p256 import decode_base64url, encode_base64url, is_valid_public_key

from .base import ApiTestCase

# Clé publique P-256 de la RFC 6979 (annexe A.2.5), en base64url.
PUBLIC_KEY = encode_base64url(bytes.fromhex(
    "04"
    "60FED4BA255A9D31C961EB74C6356D68C049B8923B61FA6CE669622E60F29FB6"
    "7903FE1008B8BC99A41AE9E95628BC64F2F1B20C2D7E9F5177A3C294D4462299"))


class InstallationTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée", self.owner)
        self.path = f"/api/v1/organizations/{self.org.id}/installations"
        self.login(self.owner)

    def test_public_key_shape_is_checked(self):
        raw = decode_base64url(PUBLIC_KEY)
        self.assertTrue(is_valid_public_key(raw))
        off_curve = bytearray(raw)
        off_curve[40] ^= 1
        for bad in (b"", raw[:64], raw + b"x", bytes([2]) + raw[1:33], bytes(off_curve), bytes(65), bytes([4]) + bytes([255]) * 64):
            self.assertFalse(is_valid_public_key(bad))

    def test_enroll_list_and_revoke(self):
        response = self.client.post(self.path, {"name": "Régie principale", "platform": "macOS 27", "app_version": "0.2.0",
                                                "public_key": PUBLIC_KEY}, format="json")
        self.assertEqual(response.status_code, 201, response.content)
        body = response.json()
        self.assertEqual(body["name"], "Régie principale")
        self.assertEqual(len(body["key_fingerprint"]), 64)
        self.assertFalse(body["revoked"])
        self.assertNotIn("public_key", body)  # la liste montre l'empreinte, pas la clé

        # Même clé une seconde fois : refusé.
        again = self.client.post(self.path, {"name": "Doublon", "public_key": PUBLIC_KEY}, format="json")
        self.assertProblem(again, 409, "already_enrolled")
        # Clé qui n'est pas un point de la courbe.
        bad = encode_base64url(bytes([4]) + bytes(64))
        self.assertProblem(self.client.post(self.path, {"name": "Faux", "public_key": bad}, format="json"), 400, "invalid_public_key")
        self.assertEqual(self.client.post(self.path, {"name": "Court", "public_key": "abc"}, format="json").status_code, 400)

        self.assertEqual([entry["name"] for entry in self.client.get(self.path).json()], ["Régie principale"])

        # Révocation logique : le poste reste listé, marqué révoqué.
        self.assertEqual(self.client.delete(f"{self.path}/{body['id']}").status_code, 204)
        self.assertEqual(self.client.delete(f"{self.path}/{body['id']}").status_code, 204)  # sans effet la seconde fois
        listed = self.client.get(self.path).json()[0]
        self.assertTrue(listed["revoked"])
        self.assertIsNotNone(StudioInstallation.objects.get(pk=body["id"]).revoked_at)
        actions = list(AuditEvent.objects.filter(organization=self.org, resource_type="installation").values_list("action", flat=True))
        self.assertEqual(actions, ["installation.enrolled", "installation.revoked"])

    def test_only_roles_with_the_permission_manage_installations(self):
        installation = StudioInstallation.objects.create(organization=self.org, name="Régie", public_key=PUBLIC_KEY, key_fingerprint="f")
        for role, can_read in (("viewer", False), ("operator", True), ("editor", True)):
            member = self.user(f"{role}@exemple.org")
            self.member(self.org, member, role)
            self.login(member)
            self.assertEqual(self.client.get(self.path).status_code, 200 if can_read else 403)
            body = self.assertProblem(self.client.post(self.path, {"name": "x", "public_key": PUBLIC_KEY}, format="json"), 403, "permission_denied")
            self.assertEqual(body["required_permission"], "devices.enroll")
            self.assertProblem(self.client.delete(f"{self.path}/{installation.id}"), 403, "permission_denied")
        self.assertIsNone(StudioInstallation.objects.get(pk=installation.pk).revoked_at)
        admin = self.user("admin@exemple.org")
        self.member(self.org, admin, Membership.Role.ADMIN)
        self.login(admin)
        self.assertEqual(self.client.delete(f"{self.path}/{installation.id}").status_code, 204)
