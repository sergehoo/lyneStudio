"""Cloisonnement entre organisations (critère d'acceptation 8).

Deux comptes de deux organisations ne peuvent ni lire ni modifier les données
de l'autre, y compris en changeant un identifiant à la main dans l'adresse.
"""
import uuid

from core.models import (
    AuditEvent,
    LibraryAsset,
    Membership,
    Show,
    ShowRevision,
    StudioInstallation,
)

from .base import ApiTestCase
from .test_installations import PUBLIC_KEY


class IsolationTests(ApiTestCase):
    def setUp(self):
        self.alice = self.user("alice@exemple.org")
        self.bob = self.user("bob@exemple.org")
        self.org_a = self.organization("Assemblée A", self.alice, "a")
        self.org_b = self.organization("Assemblée B", self.bob, "b")
        self.show_b = Show.objects.create(organization=self.org_b, title="Culte de B", created_by=self.bob, current_revision_number=1)
        ShowRevision.objects.create(show=self.show_b, number=1, manifest={"secret": "contenu de B"}, checksum="0" * 64, author=self.bob)
        self.asset_b = LibraryAsset.objects.create(organization=self.org_b, kind="image", name="fond de B", mime="image/png", size=3,
                                                   sha256="a" * 64, status=LibraryAsset.Status.PENDING)
        self.installation_b = StudioInstallation.objects.create(organization=self.org_b, name="Régie de B", public_key="k", key_fingerprint="f")
        self.membership_b = Membership.objects.get(organization=self.org_b, user=self.bob)
        self.login(self.alice)

    def b(self, suffix: str = "") -> str:
        return f"/api/v1/organizations/{self.org_b.id}{suffix}"

    def a(self, suffix: str = "") -> str:
        return f"/api/v1/organizations/{self.org_a.id}{suffix}"

    def test_another_organization_answers_as_if_it_did_not_exist(self):
        unknown = f"/api/v1/organizations/{uuid.uuid4()}"
        for path in ("", "/members", "/shows", "/assets", "/installations", "/audit"):
            foreign = self.client.get(self.b(path))
            self.assertProblem(foreign, 404, "not_found")
            # Même réponse qu'une organisation qui n'existe pas : son existence n'est pas révélée.
            self.assertEqual(foreign.json()["detail"], self.client.get(unknown + path).json()["detail"])
            self.assertNotIn("contenu de B", foreign.content.decode())

    def test_writes_into_another_organization_are_refused_and_change_nothing(self):
        etag = self.org_b.etag
        attempts = [
            self.client.patch(self.b(), {"name": "Piratée"}, format="json", HTTP_IF_MATCH=etag),
            self.client.post(self.b("/members"), {"email": "alice@exemple.org", "role": "owner"}, format="json"),
            self.client.patch(self.b(f"/members/{self.membership_b.id}"), {"role": "viewer"}, format="json"),
            self.client.delete(self.b(f"/members/{self.membership_b.id}")),
            self.client.post(self.b("/shows"), {"title": "Intrus"}, format="json"),
            self.client.get(self.b(f"/shows/{self.show_b.id}")),
            self.client.post(self.b(f"/shows/{self.show_b.id}/revisions"), {"base_revision": 1, "manifest": {}}, format="json",
                             HTTP_IF_MATCH='"rev-1"', HTTP_IDEMPOTENCY_KEY="k1"),
            self.client.post(self.b("/assets/uploads"), {"name": "x", "kind": "image", "mime": "image/png", "size": 1, "sha256": "b" * 64},
                             format="json"),
            self.client.post(self.b(f"/assets/{self.asset_b.id}/complete"), HTTP_IDEMPOTENCY_KEY="k2"),
            self.client.post(self.b("/installations"), {"name": "Intrus", "public_key": PUBLIC_KEY}, format="json"),
            self.client.delete(self.b(f"/installations/{self.installation_b.id}")),
        ]
        for response in attempts:
            self.assertProblem(response, 404, "not_found")

        self.org_b.refresh_from_db()
        self.assertEqual(self.org_b.name, "Assemblée B")
        self.assertEqual(Membership.objects.filter(organization=self.org_b).count(), 1)
        self.assertEqual(Membership.objects.get(pk=self.membership_b.pk).role, "owner")
        self.assertEqual(Show.objects.filter(organization=self.org_b).count(), 1)
        self.assertEqual(ShowRevision.objects.filter(show=self.show_b).count(), 1)
        self.assertEqual(LibraryAsset.objects.filter(organization=self.org_b).count(), 1)
        self.assertEqual(StudioInstallation.objects.filter(organization=self.org_b).count(), 1)
        self.assertIsNone(StudioInstallation.objects.get(pk=self.installation_b.pk).revoked_at)
        self.assertFalse(AuditEvent.objects.filter(organization=self.org_b).exists())

    def test_swapping_an_identifier_under_my_own_organization_gives_nothing(self):
        """Le compte a tous les droits dans A : cela ne lui ouvre aucune ressource de B."""
        attempts = [
            self.client.get(self.a(f"/shows/{self.show_b.id}")),
            self.client.post(self.a(f"/shows/{self.show_b.id}/revisions"), {"base_revision": 1, "manifest": {"vol": True}}, format="json",
                             HTTP_IF_MATCH='"rev-1"', HTTP_IDEMPOTENCY_KEY="k3"),
            self.client.patch(self.a(f"/members/{self.membership_b.id}"), {"role": "viewer"}, format="json"),
            self.client.delete(self.a(f"/members/{self.membership_b.id}")),
            self.client.post(self.a(f"/assets/{self.asset_b.id}/complete"), HTTP_IDEMPOTENCY_KEY="k4"),
            self.client.delete(self.a(f"/installations/{self.installation_b.id}")),
        ]
        for response in attempts:
            self.assertProblem(response, 404, "not_found")
            self.assertNotIn("contenu de B", response.content.decode())
        self.assertEqual(ShowRevision.objects.filter(show=self.show_b).count(), 1)
        self.assertTrue(Membership.objects.filter(pk=self.membership_b.pk, role="owner").exists())
        self.assertIsNone(StudioInstallation.objects.get(pk=self.installation_b.pk).revoked_at)

    def test_an_organization_identifier_in_the_body_grants_nothing(self):
        response = self.client.post(self.a("/shows"), {"title": "Culte de A", "organization": str(self.org_b.id),
                                                       "organization_id": str(self.org_b.id)}, format="json")
        self.assertEqual(response.status_code, 201, response.content)
        created = Show.objects.get(pk=response.json()["id"])
        self.assertEqual(created.organization_id, self.org_a.id)
        self.assertEqual(Show.objects.filter(organization=self.org_b).count(), 1)

    def test_lists_never_mix_organizations(self):
        Show.objects.create(organization=self.org_a, title="Culte de A", created_by=self.alice)
        LibraryAsset.objects.create(organization=self.org_a, kind="image", name="fond de A", mime="image/png", size=1, sha256="c" * 64,
                                    status=LibraryAsset.Status.READY)
        self.asset_b.status = LibraryAsset.Status.READY
        self.asset_b.save()
        self.assertEqual([show["title"] for show in self.client.get(self.a("/shows")).json()["results"]], ["Culte de A"])
        self.assertEqual([asset["name"] for asset in self.client.get(self.a("/assets")).json()["results"]], ["fond de A"])
        self.assertEqual([entry["name"] for entry in self.client.get("/api/v1/organizations").json()], ["Assemblée A"])
        self.assertEqual(self.client.get(self.a("/installations")).json(), [])

    def test_suspended_or_merely_invited_accounts_have_no_access(self):
        carol = self.user("carol@exemple.org")
        suspended = self.member(self.org_b, carol, Membership.Role.ADMIN, Membership.Status.SUSPENDED)
        Membership.objects.create(organization=self.org_b, invited_email="alice@exemple.org", role="admin", status="invited")
        self.login(carol)
        self.assertProblem(self.client.get(self.b("/shows")), 404, "not_found")
        self.login(self.alice)  # invitée mais pas encore membre
        self.assertProblem(self.client.get(self.b("/shows")), 404, "not_found")
        # Rétablie, l'adhésion redonne l'accès : le refus tenait bien à l'état.
        suspended.status = Membership.Status.ACTIVE
        suspended.save()
        self.login(carol)
        self.assertEqual(self.client.get(self.b("/shows")).status_code, 200)
