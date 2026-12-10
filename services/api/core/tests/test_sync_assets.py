"""Médias des postes : dépôt par le poste qui publie, reprise par les autres, contenu immuable."""
import hashlib
import json
import uuid

from django.test import override_settings

from core.models import AuditEvent, ChangeLogEntry, LibraryAsset
from core.storage import storage

from .base import ApiTestCase
from .test_sync import Station


def announcement(content: bytes, asset_id=None, **overrides) -> dict:
    body = {"id": str(asset_id or uuid.uuid4()), "name": "mire.png", "kind": "image", "mime": "image/png", "size": len(content),
            "sha256": hashlib.sha256(content).hexdigest(), "provenance": {"source": "Fabriqué pour l'essai", "rights_status": "owned"}}
    body.update(overrides)
    return body


class SyncAssetTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée A", self.owner, "a")
        self.station = Station(self, self.org, "Régie principale")
        self.second = Station(self, self.org, "Régie de secours")
        self.base = f"/api/v1/organizations/{self.org.id}/sync/assets"
        self.content = b"contenu d'un media d'essai " * 300

    def put(self, url: str, content: bytes, mime: str = "image/png"):
        return self.client.put(url, data=content, content_type=mime)

    def deposit(self, station, content: bytes, **overrides) -> str:
        body = announcement(content, **overrides)
        announced = station.post(self.base, body)
        self.assertEqual(announced.status_code, 201, announced.content)
        self.assertEqual(self.put(announced.json()["upload_url"], content, body["mime"]).status_code, 200)
        done = station.post(f"{self.base}/{body['id']}/complete", {})
        self.assertEqual(done.status_code, 200, done.content)
        return body["id"]

    def test_a_station_deposits_a_file_and_another_takes_it_back_identical(self):
        body = announcement(self.content)
        announced = self.station.post(self.base, body)
        self.assertEqual(announced.status_code, 201, announced.content)
        self.assertEqual(announced.json()["status"], "upload")
        self.assertEqual(announced.json()["upload_method"], "PUT")
        # Tant que le contenu n'est pas arrivé et vérifié, personne ne peut le reprendre.
        self.assertProblem(self.second.get(f"{self.base}/{body['id']}"), 409, "asset_not_ready")
        self.assertProblem(self.second.get(f"{self.base}/{body['id']}/content"), 409, "asset_not_ready")

        self.assertEqual(self.put(announced.json()["upload_url"], self.content).status_code, 200)
        done = self.station.post(f"{self.base}/{body['id']}/complete", {})
        self.assertEqual(done.status_code, 200, done.content)
        self.assertEqual(done.json()["status"], "ready")

        asset = LibraryAsset.objects.get(pk=body["id"])
        self.assertEqual((asset.organization_id, asset.created_by_installation_id, asset.created_by_id),
                         (self.org.id, self.station.installation.id, None))
        self.assertEqual(asset.storage_key, f"{self.org.id}/{asset.id}")          # la clé de stockage ne vient jamais du poste
        self.assertTrue(ChangeLogEntry.objects.filter(organization=self.org, resource_type="asset", resource_id=asset.id).exists())
        self.assertTrue(AuditEvent.objects.filter(action="asset.ready", actor_installation=self.station.installation).exists())

        # L'autre poste lit la fiche, puis le contenu, à l'octet près.
        info = self.second.get(f"{self.base}/{body['id']}")
        self.assertEqual(info.status_code, 200)
        self.assertEqual((info.json()["sha256"], info.json()["size"], info.json()["name"]), (body["sha256"], len(self.content), "mire.png"))
        download = self.second.get(f"{self.base}/{body['id']}/content")
        self.assertEqual(download.status_code, 200)
        received = b"".join(download.streaming_content)
        self.assertEqual(received, self.content)
        self.assertEqual(download["X-Lyne-Sha256"], body["sha256"])
        self.assertEqual(download["Content-Length"], str(len(self.content)))
        self.assertEqual(download["Content-Type"], "image/png")
        self.assertIn("attachment", download["Content-Disposition"])
        self.assertEqual(download["X-Content-Type-Options"], "nosniff")

        # Les membres le voient dans la bibliothèque de l'organisation.
        self.login(self.owner)
        listed = self.client.get(f"/api/v1/organizations/{self.org.id}/assets").json()["results"]
        self.assertEqual([entry["id"] for entry in listed], [body["id"]])

    def test_content_already_there_is_not_sent_again(self):
        asset_id = self.deposit(self.station, self.content)
        # Le même poste, ou un autre qui a le même fichier sous le même identifiant : rien à envoyer.
        for station in (self.station, self.second):
            again = station.post(self.base, announcement(self.content, asset_id))
            self.assertEqual(again.status_code, 200, again.content)
            self.assertEqual(again.json()["status"], "present")
            self.assertNotIn("upload_url", again.json())
        self.assertEqual(LibraryAsset.objects.count(), 1)

    def test_a_published_media_never_changes(self):
        asset_id = self.deposit(self.station, self.content)
        other = b"un autre contenu sous le meme identifiant"
        refused = self.assertProblem(self.second.post(self.base, announcement(other, asset_id)), 409, "asset_content_differs")
        self.assertEqual(refused["current_sha256"], hashlib.sha256(self.content).hexdigest())
        asset = LibraryAsset.objects.get(pk=asset_id)
        self.assertEqual(asset.sha256, hashlib.sha256(self.content).hexdigest())
        self.assertEqual(b"".join(self.second.get(f"{self.base}/{asset_id}/content").streaming_content), self.content)

    def test_an_unfinished_deposit_can_be_started_over(self):
        body = announcement(self.content)
        first = self.station.post(self.base, body).json()
        self.assertEqual(self.put(first["upload_url"], self.content[:100]).status_code, 200)        # envoi interrompu
        refused = self.assertProblem(self.station.post(f"{self.base}/{body['id']}/complete", {}), 422, "checksum_mismatch")
        self.assertEqual(refused["received_size"], 100)
        self.assertEqual(LibraryAsset.objects.get(pk=body["id"]).status, "pending")
        self.assertIsNone(storage().inspect(f"{self.org.id}/{body['id']}"))                        # le contenu partiel est supprimé
        self.assertProblem(self.station.post(f"{self.base}/{body['id']}/complete", {}), 422, "upload_missing")

        # Nouvelle annonce — au besoin d'un contenu corrigé — puis dépôt complet.
        corrected = self.content + b" (corrige)"
        second = self.second.post(self.base, announcement(corrected, body["id"], name="mire-corrigee.png"))
        self.assertEqual(second.status_code, 201, second.content)
        self.assertNotEqual(second.json()["upload_url"], first["upload_url"])
        self.assertProblem(self.put(first["upload_url"], self.content), 403, "upload_url_invalid")   # l'ancienne adresse ne vaut plus
        self.assertEqual(self.put(second.json()["upload_url"], corrected).status_code, 200)
        self.assertEqual(self.second.post(f"{self.base}/{body['id']}/complete", {}).status_code, 200)
        asset = LibraryAsset.objects.get(pk=body["id"])
        self.assertEqual((asset.status, asset.name, asset.size), ("ready", "mire-corrigee.png", len(corrected)))
        self.assertEqual(asset.created_by_installation_id, self.second.installation.id)

    def test_announcements_are_validated(self):
        for change in ({"sha256": "pas-une-empreinte"}, {"mime": "n'importe quoi"}, {"kind": "document"}, {"size": 0},
                       {"id": "pas-un-uuid"}, {"name": ""}, {"provenance": {"rights_status": "volé"}}):
            self.assertProblem(self.station.post(self.base, announcement(self.content, **change)), 400, "validation_error")
        with override_settings(LYNE_UPLOAD_MAX_BYTES=1000):
            self.assertProblem(self.station.post(self.base, announcement(self.content)), 413, "asset_too_large")
        self.assertEqual(LibraryAsset.objects.count(), 0)

    def test_only_enrolled_stations_of_the_organization_reach_its_media(self):
        asset_id = self.deposit(self.station, self.content)
        bob = self.user("bob@exemple.org")
        org_b = self.organization("Assemblée B", bob, "b")
        stranger = Station(self, org_b, "Régie d'ailleurs")
        base_b = f"/api/v1/organizations/{org_b.id}/sync/assets"

        # Sans signature, ou par une session de membre : rien.
        self.assertProblem(self.client.get(f"{self.base}/{asset_id}/content"), 401, "installation_not_authenticated")
        self.login(self.owner)
        self.assertProblem(self.client.get(f"{self.base}/{asset_id}/content"), 401, "installation_not_authenticated")
        self.client.logout()

        # Un poste d'une autre organisation : ni par le chemin de l'organisation visée, ni par le sien.
        for path in (f"{self.base}/{asset_id}", f"{self.base}/{asset_id}/content", f"{base_b}/{asset_id}", f"{base_b}/{asset_id}/content"):
            self.assertProblem(stranger.get(path), 404, "not_found")
        self.assertProblem(stranger.post(f"{base_b}/{asset_id}/complete", {}), 404, "not_found")
        # Il ne peut pas non plus s'approprier l'identifiant, ni apprendre quoi que ce soit du média.
        refused = self.assertProblem(stranger.post(base_b, announcement(b"autre contenu", asset_id)), 409, "identifier_unavailable")
        self.assertNotIn("current_sha256", refused)
        self.assertEqual(LibraryAsset.objects.get(pk=asset_id).organization_id, self.org.id)

        # Un poste révoqué ne dépose ni ne reprend plus rien.
        self.login(self.owner)
        self.assertEqual(self.client.delete(f"/api/v1/organizations/{self.org.id}/installations/{self.second.installation.id}").status_code, 204)
        self.client.logout()
        self.assertProblem(self.second.get(f"{self.base}/{asset_id}/content"), 401, "installation_revoked")
        self.assertProblem(self.second.post(self.base, announcement(b"apres revocation")), 401, "installation_revoked")
        self.assertEqual(LibraryAsset.objects.count(), 1)

    def test_a_missing_file_on_the_server_is_said_plainly(self):
        asset_id = self.deposit(self.station, self.content)
        storage().delete(f"{self.org.id}/{asset_id}")
        self.assertProblem(self.second.get(f"{self.base}/{asset_id}/content"), 404, "asset_content_missing")
        self.assertTrue(AuditEvent.objects.filter(action="asset.content_missing", outcome="failed").exists())
        self.assertProblem(self.second.get(f"{self.base}/{uuid.uuid4()}"), 404, "not_found")

    def test_requests_for_media_are_signed_like_any_other(self):
        asset_id = self.deposit(self.station, self.content)
        path = f"{self.base}/{asset_id}/content"
        headers = self.station.headers("GET", path)
        self.assertEqual(self.client.get(path, **headers).status_code, 200)
        self.assertProblem(self.client.get(path, **headers), 401, "replayed_request")                      # rejouée telle quelle
        other = self.station.headers("GET", f"{self.base}/{asset_id}")                                    # signée pour une autre adresse
        self.assertProblem(self.client.get(path, **other), 401, "installation_not_authenticated")
        body = json.dumps(announcement(self.content)).encode()
        self.assertProblem(self.client.post(self.base, data=body, content_type="application/json"), 401, "installation_not_authenticated")
