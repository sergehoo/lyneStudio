"""Médias : annonce, téléversement à une adresse signée, vérification, refus."""
import hashlib
from datetime import timedelta
from pathlib import Path

from django.conf import settings
from django.utils import timezone
from rest_framework.test import APIClient

from core.models import AuditEvent, ChangeLogEntry, LibraryAsset, UploadIntent
from core.storage import LocalDiskStorage

from .base import ApiTestCase, SecureClient

CONTENT = b"\x89PNG\r\n\x1a\n" + bytes(range(256)) * 20


class AssetTests(ApiTestCase):
    def setUp(self):
        self.alice = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée", self.alice)
        self.base = f"/api/v1/organizations/{self.org.id}/assets"
        self.login(self.alice)

    def announce(self, content=CONTENT, **changes):
        body = {"name": "Fond d'accueil", "kind": "image", "mime": "image/png", "size": len(content),
                "sha256": hashlib.sha256(content).hexdigest(),
                "provenance": {"source": "photo de l'équipe", "license": "usage interne", "rights_status": "owned"}}
        body.update(changes)
        return self.client.post(f"{self.base}/uploads", body, format="json")

    def put(self, url, content=CONTENT, content_type="image/png", client=None):
        # L'adresse signée suffit : aucun cookie de session n'est nécessaire.
        return (client or SecureClient()).put(url, data=content, content_type=content_type)

    def complete(self, asset_id, key="finalisation"):
        return self.client.post(f"{self.base}/{asset_id}/complete", HTTP_IDEMPOTENCY_KEY=key)

    def test_announce_upload_verify_and_list(self):
        announced = self.announce()
        self.assertEqual(announced.status_code, 201, announced.content)
        intent = announced.json()
        asset_id = intent["asset"]["id"]
        self.assertEqual(intent["asset"]["status"], "pending")
        self.assertEqual(intent["upload_method"], "PUT")
        self.assertIn("signature=", intent["upload_url"])
        self.assertTrue(intent["upload_url"].startswith("https://"))

        # Tant que le contenu n'est pas vérifié, le média n'apparaît pas dans la bibliothèque.
        self.assertEqual(self.client.get(self.base).json()["results"], [])
        self.assertProblem(self.complete(asset_id, key="trop-tôt"), 422, "upload_missing")

        received = self.put(intent["upload_url"])
        self.assertEqual(received.status_code, 200, received.content)
        self.assertEqual(received.json()["received_bytes"], len(CONTENT))

        done = self.complete(asset_id)
        self.assertEqual(done.status_code, 200, done.content)
        self.assertEqual(done.json()["status"], "ready")
        self.assertEqual(done.json()["provenance"]["rights_status"], "owned")  # les droits déclarés suivent le média
        listed = self.client.get(self.base).json()["results"]
        self.assertEqual([asset["id"] for asset in listed], [asset_id])

        # Le contenu est rangé sous une clé choisie par le serveur, à l'identique.
        stored = Path(settings.LYNE_MEDIA_ROOT) / str(self.org.id) / asset_id
        self.assertEqual(stored.read_bytes(), CONTENT)
        self.assertTrue(ChangeLogEntry.objects.filter(organization=self.org, resource_type="asset", resource_id=asset_id).exists())

        # Finalisation rejouée : même réponse, rien de plus.
        self.assertEqual(self.complete(asset_id).json(), done.json())
        self.assertEqual(ChangeLogEntry.objects.filter(resource_type="asset").count(), 1)
        self.assertProblem(self.client.post(f"{self.base}/{asset_id}/complete"), 400, "idempotency_key_required")

    def test_content_that_differs_from_the_announcement_is_deleted(self):
        intent = self.announce().json()
        asset_id = intent["asset"]["id"]
        tampered = bytes(CONTENT[:-1]) + b"X"  # même taille, autre contenu
        self.assertEqual(self.put(intent["upload_url"], tampered).status_code, 200)

        body = self.assertProblem(self.complete(asset_id), 422, "checksum_mismatch")
        self.assertEqual(body["expected_size"], len(CONTENT))
        self.assertEqual(LibraryAsset.objects.get(pk=asset_id).status, "pending")
        self.assertFalse((Path(settings.LYNE_MEDIA_ROOT) / str(self.org.id) / asset_id).exists())  # rien n'est gardé
        self.assertEqual(self.client.get(self.base).json()["results"], [])
        self.assertTrue(AuditEvent.objects.filter(action="asset.upload_rejected", outcome="rejected").exists())

        # Le bon contenu peut alors être envoyé à la même adresse, tant qu'elle est valable.
        self.assertEqual(self.put(intent["upload_url"]).status_code, 200)
        self.assertEqual(self.complete(asset_id, key="second-essai").json()["status"], "ready")

    def test_upload_is_cut_off_beyond_the_announced_size(self):
        intent = self.announce().json()
        response = self.put(intent["upload_url"], CONTENT + b"en trop")
        self.assertEqual(response.status_code, 413)
        self.assertEqual(response.json()["code"], "asset_too_large")
        self.assertEqual(list((Path(settings.LYNE_MEDIA_ROOT) / str(self.org.id)).glob("*")), [])  # ni fichier, ni fichier partiel

    def test_upload_address_must_be_genuine_fresh_and_used_once(self):
        intent = self.announce().json()
        url = intent["upload_url"]
        asset_id = intent["asset"]["id"]

        # Signature absente, falsifiée, ou émise pour un autre média.
        other = self.announce(name="Autre").json()
        other_signature = other["upload_url"].split("signature=")[1]
        for bad in (url.split("?")[0], url[:-3] + "abc", url.split("signature=")[0] + "signature=" + other_signature):
            response = self.put(bad)
            self.assertEqual(response.status_code, 403, bad)
            self.assertEqual(response.json()["code"], "upload_url_invalid")
        # Type de contenu différent de l'annonce.
        self.assertEqual(self.put(url, content_type="video/mp4").status_code, 415)
        # Méthode autre que PUT.
        self.assertEqual(SecureClient().post(url, data=CONTENT, content_type="image/png").status_code, 405)

        # Adresse expirée.
        UploadIntent.objects.filter(asset_id=asset_id).update(expires_at=timezone.now() - timedelta(seconds=1))
        self.assertEqual(self.put(url).status_code, 403)
        UploadIntent.objects.filter(asset_id=asset_id).update(expires_at=timezone.now() + timedelta(minutes=5))

        self.assertEqual(self.put(url).status_code, 200)
        self.assertEqual(self.put(url).status_code, 409)  # une adresse ne sert qu'une fois
        self.assertEqual(self.complete(asset_id).status_code, 200)
        self.assertEqual(self.put(url).status_code, 409)  # ni après la vérification
        # En clair, l'adresse ne répond pas : redirection vers HTTPS.
        self.assertEqual(APIClient().put(url.replace("https://", "http://"), data=CONTENT, content_type="image/png").status_code, 301)

    def test_announcement_is_validated(self):
        self.assertProblem(self.announce(size=settings.LYNE_UPLOAD_MAX_BYTES + 1), 413, "asset_too_large")
        self.assertProblem(self.announce(sha256="pas-une-empreinte"), 400, "validation_error")
        self.assertProblem(self.announce(mime="n'importe quoi"), 400, "validation_error")
        self.assertProblem(self.announce(kind="document"), 400, "validation_error")
        self.assertProblem(self.announce(provenance={"rights_status": "volé"}), 400, "validation_error")
        self.assertProblem(self.announce(provenance={"clé_api": "x"}), 400, "validation_error")
        self.assertProblem(self.announce(provenance={"source": "avant\x00après"}), 400, "validation_error")
        self.assertProblem(self.announce(provenance={"source": {"imbriqué": True}}), 400, "validation_error")
        self.assertProblem(self.announce(provenance={"license": "x" * 501}), 400, "validation_error")
        self.assertEqual(LibraryAsset.objects.count(), 0)

    def test_storage_keys_cannot_escape_the_media_folder(self):
        disk = LocalDiskStorage()
        for key in ("../dehors", "a/../../dehors", "/etc/passwd"):
            with self.assertRaises(ValueError):
                disk.write(key, iter([b"x"]), max_bytes=10)
        self.assertIsNone(disk.inspect("organisation/absent"))
