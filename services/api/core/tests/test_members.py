"""Membres, invitations, rôles et permissions nommées."""
from core.models import AuditEvent, Membership
from core.permissions import ALL_PERMISSIONS, ROLE_PERMISSIONS

from .base import ApiTestCase


class MemberTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org", "Alice")
        self.org = self.organization("Assemblée", self.owner)
        self.base = f"/api/v1/organizations/{self.org.id}"
        self.login(self.owner)

    def test_invitation_is_recorded_the_same_way_whether_the_account_exists_or_not(self):
        self.user("bob@exemple.org", "Bob")
        known = self.client.post(f"{self.base}/members", {"email": "Bob@Exemple.org", "role": "editor"}, format="json")
        unknown = self.client.post(f"{self.base}/members", {"email": "nouvelle@exemple.org", "role": "viewer"}, format="json")
        self.assertEqual(known.status_code, 201, known.content)
        self.assertEqual(unknown.status_code, 201, unknown.content)
        # Même forme de réponse : on ne peut pas en déduire qui a un compte.
        self.assertEqual(set(known.json()), set(unknown.json()))
        self.assertEqual(known.json()["status"], "invited")
        self.assertEqual(known.json()["display_name"], "")
        self.assertEqual(unknown.json()["email"], "nouvelle@exemple.org")

        self.assertProblem(self.client.post(f"{self.base}/members", {"email": "bob@exemple.org", "role": "viewer"}, format="json"),
                           409, "already_member")
        self.assertProblem(self.client.post(f"{self.base}/members", {"email": "alice@exemple.org", "role": "viewer"}, format="json"),
                           409, "already_member")
        self.assertProblem(self.client.post(f"{self.base}/members", {"email": "x@exemple.org", "role": "roi"}, format="json"),
                           400, "validation_error")

    def test_only_the_invited_person_can_accept(self):
        bob = self.user("bob@exemple.org")
        carol = self.user("carol@exemple.org")
        invitation_id = self.client.post(f"{self.base}/members", {"email": "bob@exemple.org", "role": "editor"}, format="json").json()["id"]

        # Invité, Bob n'a encore aucun accès.
        self.login(bob)
        self.assertProblem(self.client.get(f"{self.base}/shows"), 404, "not_found")
        me = self.client.get("/api/v1/me").json()
        self.assertEqual(me["organizations"], [])
        self.assertEqual([entry["name"] for entry in me["invitations"]], ["Assemblée"])
        self.assertEqual(me["invitations"][0]["permissions"], [])

        # Une autre personne ne voit pas l'invitation et ne peut pas l'accepter.
        self.login(carol)
        self.assertEqual(self.client.get("/api/v1/me").json()["invitations"], [])
        self.assertProblem(self.client.post(f"/api/v1/invitations/{invitation_id}/accept"), 404, "not_found")
        # Un administrateur ne peut pas « accepter » à la place de l'invité.
        self.login(self.owner)
        self.assertProblem(self.client.patch(f"{self.base}/members/{invitation_id}", {"status": "active"}, format="json"),
                           409, "invitation_pending")

        self.login(bob)
        accepted = self.client.post(f"/api/v1/invitations/{invitation_id}/accept")
        self.assertEqual(accepted.status_code, 200, accepted.content)
        self.assertEqual(accepted.json()["role"], "editor")
        self.assertIn("shows.write", accepted.json()["permissions"])
        self.assertEqual(self.client.get(f"{self.base}/shows").status_code, 200)
        self.assertProblem(self.client.post(f"/api/v1/invitations/{invitation_id}/accept"), 404, "not_found")  # une seule fois

    def test_role_change_suspension_and_removal(self):
        bob = self.user("bob@exemple.org")
        membership = self.member(self.org, bob, Membership.Role.VIEWER)
        path = f"{self.base}/members/{membership.id}"

        self.assertEqual(self.client.patch(path, {"role": "editor"}, format="json").json()["role"], "editor")
        self.assertProblem(self.client.patch(path, {}, format="json"), 400, "validation_error")

        suspended = self.client.patch(path, {"status": "suspended"}, format="json")
        self.assertEqual(suspended.json()["status"], "suspended")
        self.login(bob)
        self.assertProblem(self.client.get(f"{self.base}/shows"), 404, "not_found")  # effet immédiat

        self.login(self.owner)
        self.assertEqual(self.client.delete(path).status_code, 204)
        self.assertFalse(Membership.objects.filter(pk=membership.pk).exists())
        self.assertProblem(self.client.delete(path), 404, "not_found")
        actions = list(AuditEvent.objects.filter(organization=self.org, resource_type="membership").order_by("id").values_list("action", flat=True))
        self.assertEqual(actions, ["member.updated", "member.updated", "member.removed"])

    def test_an_organization_always_keeps_an_owner(self):
        own = Membership.objects.get(organization=self.org, user=self.owner)
        path = f"{self.base}/members/{own.id}"
        self.assertProblem(self.client.patch(path, {"role": "admin"}, format="json"), 409, "last_owner")
        self.assertProblem(self.client.patch(path, {"status": "suspended"}, format="json"), 409, "last_owner")
        self.assertProblem(self.client.delete(path), 409, "last_owner")
        self.assertEqual(Membership.objects.get(pk=own.pk).role, "owner")

        # Avec un second propriétaire, le premier peut se retirer.
        second = self.member(self.org, self.user("bob@exemple.org"), Membership.Role.OWNER)
        self.assertEqual(self.client.patch(path, {"role": "admin"}, format="json").status_code, 200)
        self.assertEqual(Membership.objects.get(pk=second.pk).role, "owner")

    def test_administrators_cannot_create_or_touch_owners(self):
        admin = self.user("admin@exemple.org")
        admin_membership = self.member(self.org, admin, Membership.Role.ADMIN)
        own = Membership.objects.get(organization=self.org, user=self.owner)
        self.login(admin)
        for response in (
            self.client.post(f"{self.base}/members", {"email": "x@exemple.org", "role": "owner"}, format="json"),
            self.client.patch(f"{self.base}/members/{admin_membership.id}", {"role": "owner"}, format="json"),
            self.client.patch(f"{self.base}/members/{own.id}", {"role": "viewer"}, format="json"),
            self.client.delete(f"{self.base}/members/{own.id}"),
        ):
            self.assertEqual(self.assertProblem(response, 403, "permission_denied")["required_permission"], "owners.manage")
        self.assertEqual(Membership.objects.get(pk=own.pk).role, "owner")
        self.assertEqual(self.client.post(f"{self.base}/members", {"email": "y@exemple.org", "role": "editor"}, format="json").status_code, 201)


class RoleTests(ApiTestCase):
    """Chaque rôle ne fait que ce que ses permissions nommées permettent."""

    EXPECTED = {
        # rôle : (lire services, écrire services, lire membres, inviter, réglages, audit)
        "viewer": (200, 403, 403, 403, 403, 403),
        "operator": (200, 403, 403, 403, 403, 403),
        "editor": (200, 201, 200, 403, 403, 403),
        "admin": (200, 201, 200, 201, 200, 200),
        "owner": (200, 201, 200, 201, 200, 200),
    }

    def test_permission_matrix(self):
        founder = self.user("fondateur@exemple.org")
        org = self.organization("Assemblée", founder)
        base = f"/api/v1/organizations/{org.id}"
        for role, expected in self.EXPECTED.items():
            account = self.user(f"{role}@exemple.org")
            self.member(org, account, role)
            self.login(account)
            etag = self.client.get(base)["ETag"]
            results = (
                self.client.get(f"{base}/shows").status_code,
                self.client.post(f"{base}/shows", {"title": f"Culte de {role}"}, format="json").status_code,
                self.client.get(f"{base}/members").status_code,
                self.client.post(f"{base}/members", {"email": f"invite-{role}@exemple.org", "role": "viewer"}, format="json").status_code,
                self.client.patch(base, {"language": "fr"}, format="json", HTTP_IF_MATCH=etag).status_code,
                self.client.get(f"{base}/audit").status_code,
            )
            self.assertEqual(results, expected, role)

    def test_role_tables_are_consistent(self):
        self.assertTrue(ROLE_PERMISSIONS["viewer"] <= ROLE_PERMISSIONS["editor"] <= ROLE_PERMISSIONS["admin"] < ROLE_PERMISSIONS["owner"])
        self.assertEqual(ROLE_PERMISSIONS["owner"] - ROLE_PERMISSIONS["admin"], {"owners.manage"})
        self.assertNotIn("shows.write", ROLE_PERMISSIONS["operator"])
        self.assertEqual(sorted(ROLE_PERMISSIONS["owner"]), ALL_PERMISSIONS)
        # Aucune permission ne concerne le direct : il reste sur l'API locale de Lyne Studio.
        self.assertFalse([name for name in ALL_PERMISSIONS if name.startswith(("live.", "output.", "show.next"))])


class OrganizationTests(ApiTestCase):
    def setUp(self):
        self.alice = self.user("alice@exemple.org")
        self.login(self.alice)

    def test_create_read_and_update_with_precondition(self):
        created = self.client.post("/api/v1/organizations", {"name": "Église du Centre", "slug": "centre", "timezone": "Europe/Paris"},
                                   format="json")
        self.assertEqual(created.status_code, 201, created.content)
        org_id = created.json()["id"]
        path = f"/api/v1/organizations/{org_id}"
        self.assertEqual(Membership.objects.get(organization_id=org_id, user=self.alice).role, "owner")  # le créateur en est propriétaire

        self.assertProblem(self.client.post("/api/v1/organizations", {"name": "Autre", "slug": "centre"}, format="json"), 400, "validation_error")
        self.assertProblem(self.client.post("/api/v1/organizations", {"name": "Autre", "slug": "autre", "timezone": "Mars/Olympus"},
                                            format="json"), 400, "validation_error")

        read = self.client.get(path)
        etag = read["ETag"]
        self.assertProblem(self.client.patch(path, {"name": "Renommée"}, format="json"), 428, "precondition_required")
        updated = self.client.patch(path, {"name": "Renommée", "settings": {"accueil": "Bienvenue"}, "slug": "ignoré"}, format="json",
                                    HTTP_IF_MATCH=etag)
        self.assertEqual(updated.status_code, 200, updated.content)
        self.assertEqual(updated.json()["name"], "Renommée")
        self.assertEqual(updated.json()["slug"], "centre")  # le nom court ne se change pas ainsi
        self.assertNotEqual(updated["ETag"], etag)

        # Modification concurrente : l'ancien ETag ne vaut plus.
        stale = self.client.patch(path, {"name": "Écrasée"}, format="json", HTTP_IF_MATCH=etag)
        self.assertEqual(self.assertProblem(stale, 412, "precondition_failed")["current_etag"], updated["ETag"])
        self.assertEqual(self.client.get(path).json()["name"], "Renommée")
