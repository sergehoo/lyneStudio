"""Services, révisions immuables, concurrence et idempotence (critère d'acceptation 9)."""
import uuid

from django.db import connection, transaction
from django.db.utils import DatabaseError

from core.models import AuditEvent, ChangeLogEntry, Show, ShowRevision, checksum_of

from .base import ApiTestCase


class ShowTests(ApiTestCase):
    def setUp(self):
        self.alice = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée", self.alice)
        self.base = f"/api/v1/organizations/{self.org.id}/shows"
        self.login(self.alice)

    def create(self, title="Culte du 20 décembre", manifest=None):
        body = {"title": title}
        if manifest is not None:
            body["manifest"] = manifest
        response = self.client.post(self.base, body, format="json")
        self.assertEqual(response.status_code, 201, response.content)
        return response

    def revise(self, show_id, base_revision, manifest, key=None, etag=None, **extra):
        headers = {"HTTP_IDEMPOTENCY_KEY": key or str(uuid.uuid4()), "HTTP_IF_MATCH": etag or f'"rev-{base_revision}"'}
        headers.update(extra)
        return self.client.post(f"{self.base}/{show_id}/revisions", {"base_revision": base_revision, "manifest": manifest},
                                format="json", **headers)

    def test_create_read_and_publish_revisions(self):
        manifest = {"schema": 1, "name": "Culte", "items": [{"kind": "song", "title": "Chant d'exemple"}]}
        created = self.create(manifest=manifest)
        show_id = created.json()["id"]
        self.assertEqual(created["ETag"], '"rev-1"')
        self.assertEqual(created.json()["current_revision"], 1)

        read = self.client.get(f"{self.base}/{show_id}")
        self.assertEqual(read.status_code, 200)
        self.assertEqual(read["ETag"], '"rev-1"')
        revision = read.json()["revision"]
        self.assertEqual(revision["manifest"], manifest)
        self.assertEqual(revision["checksum"], checksum_of(manifest))
        self.assertEqual(revision["number"], 1)
        self.assertIsNone(revision["parent_number"])
        self.assertEqual(revision["author_email"], "alice@exemple.org")

        second = dict(manifest, name="Culte (corrigé)")
        published = self.revise(show_id, 1, second)
        self.assertEqual(published.status_code, 201, published.content)
        self.assertEqual(published["ETag"], '"rev-2"')
        self.assertEqual(published.json()["revision"]["number"], 2)
        self.assertEqual(published.json()["revision"]["parent_number"], 1)  # rattachée à sa révision parente

        # La révision 1 existe toujours, inchangée.
        first = ShowRevision.objects.get(show_id=show_id, number=1)
        self.assertEqual(first.manifest, manifest)
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)
        # Le fil des changements suit, pour la synchronisation.
        changes = list(ChangeLogEntry.objects.filter(organization=self.org).order_by("id").values_list("change", "revision"))
        self.assertEqual(changes, [("created", 1), ("revised", 2)])

    def test_revision_history_can_be_read_back(self):
        from core.models import StudioInstallation

        first = {"schema": 1, "name": "Culte", "items": []}
        show_id = self.create(manifest=first).json()["id"]
        second = dict(first, name="Culte (corrigé)")
        self.assertEqual(self.revise(show_id, 1, second).status_code, 201)
        # Une troisième révision publiée par un poste, comme le fait la synchronisation.
        station = StudioInstallation.objects.create(organization=self.org, name="Régie principale", public_key="x", key_fingerprint="y")
        show = Show.objects.get(pk=show_id)
        ShowRevision.objects.create(show=show, number=3, manifest={"v": 3}, checksum=checksum_of({"v": 3}),
                                    parent=show.revisions.get(number=2), author_installation=station)

        history = self.client.get(f"{self.base}/{show_id}/revisions")
        self.assertEqual(history.status_code, 200)
        entries = history.json()
        self.assertEqual([entry["number"] for entry in entries], [3, 2, 1])          # de la plus récente à la plus ancienne
        self.assertEqual([entry["parent_number"] for entry in entries], [2, 1, None])
        self.assertEqual(entries[2]["author_email"], "alice@exemple.org")
        self.assertEqual(entries[0]["author_installation_name"], "Régie principale")
        self.assertIsNone(entries[0]["author_email"])
        self.assertNotIn("manifest", entries[0])                                     # l'historique ne transporte pas les contenus

        # Chaque révision se relit telle qu'elle a été publiée.
        old = self.client.get(f"{self.base}/{show_id}/revisions/1")
        self.assertEqual(old.status_code, 200)
        self.assertEqual(old.json()["manifest"], first)
        self.assertEqual(old.json()["checksum"], checksum_of(first))
        self.assertEqual(self.client.get(f"{self.base}/{show_id}/revisions/2").json()["manifest"], second)
        self.assertProblem(self.client.get(f"{self.base}/{show_id}/revisions/9"), 404, "not_found")
        self.assertProblem(self.client.get(f"{self.base}/{uuid.uuid4()}/revisions"), 404, "not_found")

        # Un membre d'une autre organisation ne voit ni l'historique ni une révision.
        stranger = self.user("zoe@exemple.org")
        self.organization("Ailleurs", stranger, "ailleurs")
        self.client.logout()
        self.login(stranger)
        self.assertProblem(self.client.get(f"{self.base}/{show_id}/revisions"), 404, "not_found")
        self.assertProblem(self.client.get(f"{self.base}/{show_id}/revisions/1"), 404, "not_found")

    def test_show_without_manifest_starts_at_revision_zero(self):
        created = self.create()
        self.assertEqual(created.json()["current_revision"], 0)
        self.assertIsNone(created.json()["revision"])
        self.assertEqual(created["ETag"], '"rev-0"')
        self.assertEqual(self.revise(created.json()["id"], 0, {"items": []}).status_code, 201)

    def test_stale_base_gets_an_explicit_conflict_and_nothing_is_overwritten(self):
        show_id = self.create(manifest={"v": 1}).json()["id"]
        # Un autre poste publie la révision 2 pendant que le premier travaille hors ligne sur la 1.
        self.assertEqual(self.revise(show_id, 1, {"v": 2, "auteur": "autre poste"}).status_code, 201)

        conflict = self.revise(show_id, 1, {"v": 2, "auteur": "poste hors ligne"})
        body = self.assertProblem(conflict, 409, "revision_conflict")
        self.assertTrue(body["type"].endswith("/problems/revision-conflict"))
        self.assertEqual(body["title"], "La révision du service a changé")
        self.assertEqual(body["current_revision"], 2)
        self.assertEqual(body["submitted_base_revision"], 1)
        self.assertEqual(body["current_checksum"], checksum_of({"v": 2, "auteur": "autre poste"}))
        self.assertIn("Conservez vos changements locaux", body["detail"])

        # Rien n'a été écrasé ni ajouté : la révision 2 est celle de l'autre poste.
        show = Show.objects.get(pk=show_id)
        self.assertEqual(show.current_revision_number, 2)
        self.assertEqual(ShowRevision.objects.filter(show=show).count(), 2)
        self.assertEqual(ShowRevision.objects.get(show=show, number=2).manifest["auteur"], "autre poste")
        self.assertTrue(AuditEvent.objects.filter(action="show.revision_conflict", outcome="conflict").exists())

        # Même refus si l'ETag est à jour mais que base_revision ne l'est pas, et inversement.
        self.assertProblem(self.revise(show_id, 1, {"v": 3}, etag='"rev-2"'), 409, "revision_conflict")
        self.assertProblem(self.revise(show_id, 2, {"v": 3}, etag='"rev-1"'), 409, "revision_conflict")
        # Après avoir relu, le client publie sur la bonne base.
        self.assertEqual(self.revise(show_id, 2, {"v": 3, "fusion": True}).status_code, 201)

    def test_preconditions_are_required(self):
        show_id = self.create(manifest={"v": 1}).json()["id"]
        path = f"{self.base}/{show_id}/revisions"
        body = {"base_revision": 1, "manifest": {"v": 2}}
        self.assertProblem(self.client.post(path, body, format="json", HTTP_IF_MATCH='"rev-1"'), 400, "idempotency_key_required")
        self.assertProblem(self.client.post(path, body, format="json", HTTP_IDEMPOTENCY_KEY="k"), 428, "precondition_required")
        self.assertProblem(self.client.post(path, {"base_revision": 1}, format="json", HTTP_IDEMPOTENCY_KEY="k2", HTTP_IF_MATCH='"rev-1"'),
                           400, "validation_error")
        self.assertProblem(self.client.post(path, {"base_revision": 1, "manifest": [1, 2]}, format="json", HTTP_IDEMPOTENCY_KEY="k3",
                                            HTTP_IF_MATCH='"rev-1"'), 400, "validation_error")
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 1)

    def test_a_replayed_request_gets_the_original_answer_without_a_new_revision(self):
        show_id = self.create(manifest={"v": 1}).json()["id"]
        first = self.revise(show_id, 1, {"v": 2}, key="envoi-unique")
        self.assertEqual(first.status_code, 201)

        # Même requête rejouée (réponse perdue, nouvel essai du client) : réponse d'origine, pas de révision 3.
        again = self.revise(show_id, 1, {"v": 2}, key="envoi-unique")
        self.assertEqual(again.status_code, 201)
        self.assertEqual(again["Idempotent-Replay"], "true")
        self.assertEqual(again.json(), first.json())
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)

        # Même clé pour une requête différente : refusée.
        self.assertProblem(self.revise(show_id, 2, {"v": 3}, key="envoi-unique"), 422, "idempotency_key_reused")
        # Un conflit rejoué reste un conflit.
        conflict = self.revise(show_id, 1, {"v": 9}, key="en-retard")
        self.assertEqual(conflict.status_code, 409)
        self.assertEqual(self.revise(show_id, 1, {"v": 9}, key="en-retard").status_code, 409)
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)

    def test_published_revisions_cannot_be_changed_even_in_sql(self):
        show_id = self.create(manifest={"v": 1}).json()["id"]
        revision = ShowRevision.objects.get(show_id=show_id, number=1)

        revision.manifest = {"v": "falsifié"}
        with self.assertRaises(ValueError):
            revision.save()
        with self.assertRaises(ValueError):
            revision.delete()

        # Le garde-fou est dans PostgreSQL : même une écriture directe est refusée.
        for statement in ("UPDATE core_showrevision SET manifest = '{}'::jsonb WHERE id = %s",
                          "UPDATE core_showrevision SET number = 7 WHERE id = %s",
                          "DELETE FROM core_showrevision WHERE id = %s"):
            with self.assertRaises(DatabaseError), transaction.atomic(), connection.cursor() as cursor:
                cursor.execute(statement, [revision.id])
        self.assertEqual(ShowRevision.objects.get(pk=revision.pk).manifest, {"v": 1})

    def test_client_supplied_identifier_is_stable_and_unique(self):
        chosen = str(uuid.uuid4())
        created = self.client.post(self.base, {"id": chosen, "title": "Culte"}, format="json")
        self.assertEqual(created.json()["id"], chosen)
        self.assertProblem(self.client.post(self.base, {"id": chosen, "title": "Doublon"}, format="json"), 409, "already_exists")
        self.assertEqual(Show.objects.filter(organization=self.org).count(), 1)

    def test_list_is_paginated_by_cursor(self):
        for index in range(5):
            self.create(title=f"Culte {index}")
        first = self.client.get(self.base, {"limit": 2}).json()
        self.assertEqual(len(first["results"]), 2)
        self.assertIsNotNone(first["next"])
        self.assertIn("cursor=", first["next"])
        titles = [show["title"] for show in first["results"]]
        page = first
        while page["next"]:
            page = self.client.get(page["next"]).json()
            titles += [show["title"] for show in page["results"]]
        self.assertEqual(sorted(titles), [f"Culte {index}" for index in range(5)])
        self.assertEqual(titles[0], "Culte 4")  # du plus récent au plus ancien

    def test_oversized_manifest_is_refused(self):
        huge = {"texte": "x" * (1024 * 1024 + 10)}
        self.assertProblem(self.client.post(self.base, {"title": "Trop gros", "manifest": huge}, format="json"), 400, "validation_error")

    def test_text_that_cannot_be_stored_is_refused_cleanly(self):
        # Caractère nul ou demi-paire de substitution : PostgreSQL ne peut pas les garder, et l'empreinte
        # ne peut pas être calculée. Refus propre, pas une erreur interne.
        for body in (b'{"title": "Nul", "manifest": {"texte": "avant\u0000apres"}}',
                     b'{"title": "Substitut", "manifest": {"texte": "avant\ud800apres"}}',
                     b'{"title": "Cle", "manifest": {"a\u0000b": 1}}',
                     b'{"title": "Profond", "manifest": {"items": [{"slides": [{"notes": "x\udfffy"}]}]}}'):
            response = self.client.post(self.base, data=body, content_type="application/json")
            self.assertProblem(response, 400, "validation_error")
        self.assertEqual(Show.objects.count(), 0)
        # Les mêmes caractères écrits en clair dans du texte ordinaire ne gênent pas.
        fine = self.client.post(self.base, {"title": "Texte", "manifest": {"texte": "une barre \\u0000 écrite en toutes lettres"}}, format="json")
        self.assertEqual(fine.status_code, 201, fine.content)
