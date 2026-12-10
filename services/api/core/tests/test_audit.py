"""Journal d'audit : ajout seul, métadonnées minimales, lecture réservée."""
from django.db import connection, transaction
from django.db.utils import DatabaseError

from core import audit
from core.models import AuditEvent, Membership

from .base import ApiTestCase


class AuditTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée", self.owner)
        self.base = f"/api/v1/organizations/{self.org.id}"
        self.login(self.owner)

    def test_actions_are_recorded_and_readable_with_the_permission(self):
        self.client.post(f"{self.base}/shows", {"title": "Culte", "manifest": {"paroles": "TEXTE-CONFIDENTIEL-DU-SERVICE"}}, format="json")
        self.client.post(f"{self.base}/members", {"email": "bob@exemple.org", "role": "viewer"}, format="json")

        body = self.client.get(f"{self.base}/audit").json()
        actions = [event["action"] for event in body["events"]]
        self.assertEqual(actions, ["member.invited", "show.created"])  # du plus récent au plus ancien
        self.assertEqual(body["events"][0]["actor"], "user:alice@exemple.org")
        self.assertEqual(body["events"][1]["resource_type"], "show")
        self.assertIsNone(body["next_cursor"])
        # Métadonnées minimales : jamais le contenu d'un service.
        self.assertNotIn("TEXTE-CONFIDENTIEL", str(body))

        viewer = self.user("viewer@exemple.org")
        self.member(self.org, viewer, Membership.Role.VIEWER)
        self.login(viewer)
        self.assertEqual(self.assertProblem(self.client.get(f"{self.base}/audit"), 403, "permission_denied")["required_permission"], "audit.read")

    def test_pagination_by_cursor(self):
        for index in range(7):
            audit.record("essai", organization=self.org, actor=self.owner, numero=index)
        first = self.client.get(f"{self.base}/audit", {"limit": 3}).json()
        self.assertEqual([event["metadata"]["numero"] for event in first["events"]], [6, 5, 4])
        second = self.client.get(f"{self.base}/audit", {"limit": 3, "cursor": first["next_cursor"]}).json()
        self.assertEqual([event["metadata"]["numero"] for event in second["events"]], [3, 2, 1])
        last = self.client.get(f"{self.base}/audit", {"limit": 3, "cursor": second["next_cursor"]}).json()
        self.assertEqual([event["metadata"]["numero"] for event in last["events"]], [0])
        self.assertIsNone(last["next_cursor"])
        self.assertProblem(self.client.get(f"{self.base}/audit", {"cursor": "abc"}), 400, "validation_error")

    def test_sensitive_fields_never_reach_the_journal(self):
        event = audit.record("essai", organization=self.org, actor=self.owner, role="editor", password="P4SS", api_key="CLE",
                             signature="SIG", session_token="JETON", manifest={"x": 1}, payload="CONTENU", size=3, liste=[1, 2])
        self.assertEqual(event.metadata, {"role": "editor", "size": 3})

    def test_the_journal_is_append_only_in_the_database(self):
        event = audit.record("essai", organization=self.org, actor=self.owner)
        for statement in ("UPDATE core_auditevent SET outcome = 'falsifié' WHERE id = %s",
                          "UPDATE core_auditevent SET action = 'autre' WHERE id = %s",
                          "DELETE FROM core_auditevent WHERE id = %s"):
            with self.assertRaises(DatabaseError), transaction.atomic(), connection.cursor() as cursor:
                cursor.execute(statement, [event.id])
        self.assertEqual(AuditEvent.objects.get(pk=event.pk).action, "essai")

        # Seule évolution admise : la référence à un compte supprimé s'efface, le fait consigné reste.
        temporary = self.user("temporaire@exemple.org")
        trace = audit.record("essai.compte", organization=self.org, actor=temporary)
        temporary.delete()
        trace.refresh_from_db()
        self.assertIsNone(trace.actor_user)
        self.assertEqual(trace.action, "essai.compte")
