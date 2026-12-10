"""Synchronisation des postes : requêtes signées, rejeu, idempotence, conflits (critères 8 et 9)."""
import hashlib
import json
import secrets
import uuid
from datetime import datetime, timedelta, timezone

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import decode_dss_signature

from core import signatures
from core.installation_auth import signed_message
from core.models import AuditEvent, Show, ShowRevision, StudioInstallation, SyncNonce, SyncOperation, checksum_of
from core.p256 import encode_base64url, fingerprint

from .base import ApiTestCase
from .test_installations import PUBLIC_KEY


class Station:
    """Un poste Lyne Studio d'essai : sa clé privée ne quitte pas cet objet."""

    def __init__(self, test, organization, name="Régie"):
        self.key = ec.generate_private_key(ec.SECP256R1())
        raw = self.key.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
        self.installation = StudioInstallation.objects.create(organization=organization, name=name, public_key=encode_base64url(raw),
                                                              key_fingerprint=fingerprint(raw))
        self.test = test

    def sign(self, message: bytes) -> str:
        r, s = decode_dss_signature(self.key.sign(message, ec.ECDSA(hashes.SHA256())))
        return encode_base64url(r.to_bytes(32, "big") + s.to_bytes(32, "big"))

    def headers(self, method, path, body=b"", *, when=None, nonce=None, installation_id=None):
        timestamp = (when or datetime.now(timezone.utc)).isoformat().replace("+00:00", "Z")
        nonce = nonce or secrets.token_urlsafe(18)
        identifier = installation_id or str(self.installation.id)
        return {"HTTP_X_LYNE_INSTALLATION": identifier, "HTTP_X_LYNE_TIMESTAMP": timestamp, "HTTP_X_LYNE_NONCE": nonce,
                "HTTP_X_LYNE_SIGNATURE": self.sign(signed_message(identifier, method, path, timestamp, nonce, body))}

    def get(self, path, client=None, **overrides):
        return (client or self.test.client).get(path, **{**self.headers("GET", path), **overrides})

    def post(self, path, payload, key=None, client=None, **overrides):
        body = json.dumps(payload).encode()
        headers = {**self.headers("POST", path, body), "HTTP_IDEMPOTENCY_KEY": key or str(uuid.uuid4()), **overrides}
        return (client or self.test.client).post(path, data=body, content_type="application/json", **headers)


def operation(show_id, action, base, manifest, title="Culte", op_id=None):
    return {"id": op_id or str(uuid.uuid4()), "resource": "show", "resource_id": str(show_id), "action": action,
            "base_revision": base, "title": title, "manifest": manifest, "checksum": checksum_of(manifest)}


class SignatureTests(ApiTestCase):
    def test_reference_vectors_and_alterations(self):
        # RFC 6979, annexe A.2.5 : signature SHA-256 du message « sample ».
        signature = encode_base64url(bytes.fromhex(
            "EFD48B2AACB6A8FD1140DD9CD45E81D69D2C877B56AAF991C34D0EA84EAF3716"
            "F7CB1C942D657C41D436C7A1B6E29F65F3E900DBB9AFF4064DC4AB2F843ACDA8"))
        self.assertTrue(signatures.verify(PUBLIC_KEY, b"sample", signature))
        self.assertFalse(signatures.verify(PUBLIC_KEY, b"sample ", signature))
        self.assertFalse(signatures.verify(PUBLIC_KEY, b"sample", signature[:-2] + "AA"))
        self.assertFalse(signatures.verify(PUBLIC_KEY, b"sample", ""))
        self.assertFalse(signatures.verify(PUBLIC_KEY, b"sample", encode_base64url(bytes(64))))
        self.assertFalse(signatures.verify("pas-une-clé", b"sample", signature))
        self.assertFalse(signatures.verify(encode_base64url(bytes([4]) + bytes(64)), b"sample", signature))


class SyncAuthenticationTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée A", self.owner, "a")
        self.station = Station(self, self.org)
        self.changes = f"/api/v1/organizations/{self.org.id}/sync/changes"
        self.operations = f"/api/v1/organizations/{self.org.id}/sync/operations"

    def test_a_signed_request_is_accepted_without_any_session(self):
        response = self.station.get(self.changes)
        self.assertEqual(response.status_code, 200, response.content)
        self.assertEqual(response.json(), {"changes": [], "next_cursor": 0, "has_more": False})
        self.assertNotIn("sessionid", response.cookies)
        self.station.installation.refresh_from_db()
        self.assertIsNotNone(self.station.installation.last_sync_at)

    def test_missing_forged_or_altered_signatures_are_refused(self):
        self.assertProblem(self.client.get(self.changes), 401, "installation_not_authenticated")
        # Une session de membre, même propriétaire, n'ouvre pas la synchronisation des postes.
        self.login(self.owner)
        self.assertProblem(self.client.get(self.changes), 401, "installation_not_authenticated")
        self.client.logout()

        other = Station(self, self.org, "Autre poste")
        forged = other.headers("GET", self.changes, installation_id=str(self.station.installation.id))  # signé par une autre clé
        self.assertProblem(self.client.get(self.changes, **forged), 401, "installation_not_authenticated")

        # Signature valable pour un autre chemin, une autre méthode ou un autre corps.
        self.assertProblem(self.client.get(self.changes + "?cursor=5", **self.station.headers("GET", self.changes)),
                           401, "installation_not_authenticated")
        self.assertProblem(self.client.post(self.operations, data=b"{}", content_type="application/json",
                                            **self.station.headers("GET", self.operations), HTTP_IDEMPOTENCY_KEY="k"),
                           401, "installation_not_authenticated")
        payload = {"operations": [operation(uuid.uuid4(), "create", 0, {"v": 1})]}
        signed_for = json.dumps(payload).encode()
        tampered = json.dumps({"operations": [operation(uuid.uuid4(), "create", 0, {"v": "falsifié"})]}).encode()
        response = self.client.post(self.operations, data=tampered, content_type="application/json",
                                    **self.station.headers("POST", self.operations, signed_for), HTTP_IDEMPOTENCY_KEY="k2")
        self.assertProblem(response, 401, "installation_not_authenticated")
        self.assertEqual(Show.objects.count(), 0)

        unknown = self.station.headers("GET", self.changes, installation_id=str(uuid.uuid4()))
        self.assertProblem(self.client.get(self.changes, **unknown), 401, "installation_not_authenticated")
        self.assertProblem(self.client.get(self.changes, **{**self.station.headers("GET", self.changes), "HTTP_X_LYNE_INSTALLATION": "pas-un-uuid"}),
                           401, "installation_not_authenticated")

    def test_a_request_cannot_be_replayed_or_presented_late(self):
        headers = self.station.headers("GET", self.changes)
        self.assertEqual(self.client.get(self.changes, **headers).status_code, 200)
        self.assertProblem(self.client.get(self.changes, **headers), 401, "replayed_request")  # mêmes en-têtes, capturés
        self.assertEqual(SyncNonce.objects.filter(installation=self.station.installation).count(), 1)

        for shift in (timedelta(minutes=-6), timedelta(minutes=6)):
            late = self.station.headers("GET", self.changes, when=datetime.now(timezone.utc) + shift)
            self.assertProblem(self.client.get(self.changes, **late), 401, "clock_skew")
        self.assertEqual(self.station.get(self.changes).status_code, 200)

    def test_a_revoked_station_is_refused_at_once(self):
        self.login(self.owner)
        self.assertEqual(self.client.delete(f"/api/v1/organizations/{self.org.id}/installations/{self.station.installation.id}").status_code, 204)
        self.client.logout()
        self.assertProblem(self.station.get(self.changes), 401, "installation_revoked")
        payload = {"operations": [operation(uuid.uuid4(), "create", 0, {"v": 1})]}
        self.assertProblem(self.station.post(self.operations, payload), 401, "installation_revoked")
        self.assertEqual(Show.objects.count(), 0)

    def test_a_station_only_reaches_its_own_organization(self):
        bob = self.user("bob@exemple.org")
        org_b = self.organization("Assemblée B", bob, "b")
        show_b = Show.objects.create(organization=org_b, title="Culte de B", current_revision_number=1)
        ShowRevision.objects.create(show=show_b, number=1, manifest={"contenu": "de B"}, checksum=checksum_of({"contenu": "de B"}))
        foreign_changes = f"/api/v1/organizations/{org_b.id}/sync/changes"
        foreign_operations = f"/api/v1/organizations/{org_b.id}/sync/operations"

        # Signature parfaitement valide, mais pour l'organisation d'un autre : rien.
        self.assertProblem(self.station.get(foreign_changes), 404, "not_found")
        payload = {"operations": [operation(show_b.id, "revise", 1, {"vol": True})]}
        self.assertProblem(self.station.post(foreign_operations, payload), 404, "not_found")

        # Depuis sa propre organisation, viser le service d'une autre : rejeté, sans rien révéler ni toucher.
        result = self.station.post(self.operations, payload).json()["results"][0]
        self.assertEqual(result["result"], "rejected")
        self.assertEqual(result["code"], "not_found")
        hijack = self.station.post(self.operations, {"operations": [operation(show_b.id, "create", 0, {"vol": True})]}).json()["results"][0]
        self.assertEqual(hijack["result"], "rejected")
        self.assertEqual(hijack["code"], "identifier_unavailable")
        self.assertEqual(ShowRevision.objects.filter(show=show_b).count(), 1)
        self.assertEqual(Show.objects.get(pk=show_b.pk).organization_id, org_b.id)
        self.assertNotIn("de B", json.dumps(self.station.get(self.changes).json()))


class SyncOperationTests(ApiTestCase):
    def setUp(self):
        self.owner = self.user("alice@exemple.org")
        self.org = self.organization("Assemblée", self.owner)
        self.station = Station(self, self.org, "Régie principale")
        self.second = Station(self, self.org, "Régie de secours")
        self.changes = f"/api/v1/organizations/{self.org.id}/sync/changes"
        self.operations = f"/api/v1/organizations/{self.org.id}/sync/operations"

    def test_offline_work_is_pushed_then_seen_by_the_other_station(self):
        show_id = uuid.uuid4()
        first = {"schema": 1, "items": [{"kind": "song", "title": "Chant d'exemple"}]}
        second = dict(first, notes="répétition faite")
        pushed = self.station.post(self.operations, {"operations": [operation(show_id, "create", 0, first, "Culte de Noël"),
                                                                   operation(show_id, "revise", 1, second, "Culte de Noël")]})
        self.assertEqual(pushed.status_code, 200, pushed.content)
        results = pushed.json()["results"]
        self.assertEqual([result["result"] for result in results], ["applied", "applied"])
        self.assertEqual([result["revision"] for result in results], [1, 2])
        self.assertEqual(results[1]["checksum"], checksum_of(second))

        show = Show.objects.get(pk=show_id)
        self.assertEqual((show.title, show.current_revision_number, show.organization_id), ("Culte de Noël", 2, self.org.id))
        self.assertEqual(ShowRevision.objects.get(show=show, number=2).author_installation_id, self.station.installation.id)

        # L'autre poste tire les changements, dans l'ordre, avec le contenu de chaque révision.
        pulled = self.second.get(self.changes).json()
        self.assertEqual([(change["resource"], change["revision"], change["change"]) for change in pulled["changes"]],
                         [("show", 1, "created"), ("show", 2, "revised")])
        self.assertEqual(pulled["changes"][1]["manifest"], second)
        self.assertEqual(pulled["changes"][1]["checksum"], checksum_of(second))
        self.assertEqual(pulled["changes"][1]["title"], "Culte de Noël")
        self.assertFalse(pulled["has_more"])

        # Curseur : rien de neuf ensuite ; pagination par petits lots.
        cursor = pulled["next_cursor"]
        after = self.second.get(f"{self.changes}?cursor={cursor}").json()
        self.assertEqual(after, {"changes": [], "next_cursor": cursor, "has_more": False})
        page = self.second.get(f"{self.changes}?limit=1").json()
        self.assertEqual((len(page["changes"]), page["has_more"]), (1, True))
        self.assertEqual(self.second.get(f"{self.changes}?cursor={page['next_cursor']}&limit=1").json()["changes"][0]["revision"], 2)
        self.assertProblem(self.second.get(f"{self.changes}?cursor=abc"), 400, "validation_error")

        # Les membres voient ce service dans Lyne Admin.
        self.login(self.owner)
        listed = self.client.get(f"/api/v1/organizations/{self.org.id}/shows").json()["results"]
        self.assertEqual([(entry["title"], entry["current_revision"]) for entry in listed], [("Culte de Noël", 2)])

    def test_conflict_is_an_explicit_409_and_nothing_is_overwritten(self):
        show_id = uuid.uuid4()
        self.station.post(self.operations, {"operations": [operation(show_id, "create", 0, {"v": 1})]})
        # Le poste de secours publie la révision 2 pendant que le poste principal travaille hors ligne sur la 1.
        self.assertEqual(self.second.post(self.operations, {"operations": [operation(show_id, "revise", 1, {"v": 2, "par": "secours"})]}).status_code, 200)

        local = {"v": 2, "par": "poste hors ligne"}
        response = self.station.post(self.operations, {"operations": [operation(show_id, "revise", 1, local)]}, key="retour-en-ligne")
        body = self.assertProblem(response, 409, "revision_conflict")
        self.assertEqual(body["current_revision"], 2)
        self.assertEqual(body["submitted_base_revision"], 1)
        self.assertEqual(body["title"], "La révision du service a changé")
        result = body["results"][0]
        self.assertEqual(result["result"], "conflict")
        self.assertEqual(result["current_checksum"], checksum_of({"v": 2, "par": "secours"}))

        # Le contenu du serveur est intact ; celui du poste n'a pas été pris à moitié.
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)
        self.assertEqual(ShowRevision.objects.get(show_id=show_id, number=2).manifest, {"v": 2, "par": "secours"})
        self.assertTrue(AuditEvent.objects.filter(action="sync.conflict", outcome="conflict").exists())

        # Rejouée, la même requête reçoit le même 409 (pas une seconde tentative d'écriture).
        replay = self.station.post(self.operations, {"operations": [operation(show_id, "revise", 1, local, op_id=body["results"][0]["id"])]},
                                   key="retour-en-ligne")
        self.assertProblem(replay, 409, "revision_conflict")
        self.assertEqual(replay["Idempotent-Replay"], "true")

        # Après avoir relu la révision 2, le poste publie sa fusion au-dessus d'elle.
        merged = self.station.post(self.operations, {"operations": [operation(show_id, "revise", 2, {"v": 3, "fusion": True})]})
        self.assertEqual(merged.json()["results"][0]["revision"], 3)

        # L'opération en conflit, représentée dans un nouveau lot (file rejouée), reste un conflit : jamais un 200.
        # La révision courante indiquée est celle d'aujourd'hui, pas celle du premier refus.
        stale = operation(show_id, "revise", 1, local, op_id=body["results"][0]["id"])
        fresh = operation(uuid.uuid4(), "create", 0, {"v": 1}, "Autre service")
        again = self.assertProblem(self.station.post(self.operations, {"operations": [stale, fresh]}), 409, "revision_conflict")
        self.assertEqual((again["current_revision"], again["submitted_base_revision"]), (3, 1))
        self.assertEqual([(result["result"], result.get("original_result")) for result in again["results"]],
                         [("duplicate", "conflict"), ("applied", None)])
        self.assertEqual(again["results"][0]["current_checksum"], checksum_of({"v": 3, "fusion": True}))
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 3)

    def test_operations_are_idempotent_one_by_one(self):
        show_id = uuid.uuid4()
        create = operation(show_id, "create", 0, {"v": 1})
        self.assertEqual(self.station.post(self.operations, {"operations": [create]}).json()["results"][0]["result"], "applied")

        # La même opération dans un nouveau lot (file rejouée après une coupure) : déjà faite, rien n'est rejoué.
        revise = operation(show_id, "revise", 1, {"v": 2})
        again = self.station.post(self.operations, {"operations": [create, revise]}).json()["results"]
        self.assertEqual([result["result"] for result in again], ["duplicate", "applied"])
        self.assertEqual(again[0]["original_result"], "applied")
        self.assertEqual(again[0]["revision"], 1)
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)
        self.assertEqual(SyncOperation.objects.count(), 2)

        # Même identifiant d'opération pour un autre contenu, une autre base, ou repris par un autre poste : rejeté.
        reused = dict(operation(show_id, "revise", 2, {"v": "autre"}), id=create["id"])
        self.assertEqual(self.station.post(self.operations, {"operations": [reused]}).json()["results"][0]["code"], "operation_id_reused")
        other_base = dict(revise, base_revision=2)
        self.assertEqual(self.station.post(self.operations, {"operations": [other_base]}).json()["results"][0]["code"], "operation_id_reused")
        self.assertEqual(self.second.post(self.operations, {"operations": [create]}).json()["results"][0]["code"], "operation_id_reused")
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)

    def test_operation_identifiers_reveal_nothing_across_organizations(self):
        bob = self.user("bob@exemple.org")
        org_b = self.organization("Assemblée B", bob, "b")
        station_b = Station(self, org_b)
        shared_id = str(uuid.uuid4())
        mine = operation(uuid.uuid4(), "create", 0, {"v": "A"}, op_id=shared_id)
        theirs = operation(uuid.uuid4(), "create", 0, {"v": "B"}, op_id=shared_id)
        self.assertEqual(self.station.post(self.operations, {"operations": [mine]}).json()["results"][0]["result"], "applied")
        # Le même identifiant, envoyé par le poste d'une autre organisation, est traité pour lui-même.
        answer = station_b.post(f"/api/v1/organizations/{org_b.id}/sync/operations", {"operations": [theirs]})
        self.assertEqual(answer.json()["results"][0]["result"], "applied")
        self.assertEqual(Show.objects.filter(organization=org_b).count(), 1)
        self.assertEqual(SyncOperation.objects.filter(operation_id=shared_id).count(), 2)

    def test_an_oversized_request_is_refused_before_being_read(self):
        from django.conf import settings

        padding = "x" * (settings.DATA_UPLOAD_MAX_MEMORY_SIZE + 1)
        body = self.assertProblem(self.station.post(self.operations, {"operations": [], "remplissage": padding}), 413, "request_too_large")
        self.assertEqual(body["max_bytes"], settings.DATA_UPLOAD_MAX_MEMORY_SIZE)
        self.login(self.owner)
        response = self.client.post(f"/api/v1/organizations/{self.org.id}/shows", {"title": "Trop gros", "manifest": {"remplissage": padding}},
                                    format="json")
        self.assertProblem(response, 413, "request_too_large")
        self.assertEqual(Show.objects.count(), 0)

    def test_invalid_operations_are_rejected_without_blocking_the_others(self):
        show_id = uuid.uuid4()
        wrong_checksum = dict(operation(uuid.uuid4(), "create", 0, {"v": 1}), checksum="0" * 64)
        missing = operation(uuid.uuid4(), "revise", 3, {"v": 1})
        bad_base = operation(uuid.uuid4(), "create", 4, {"v": 1})
        good = operation(show_id, "create", 0, {"v": 1})
        results = self.station.post(self.operations, {"operations": [wrong_checksum, missing, bad_base, good]}).json()["results"]
        self.assertEqual([(result["result"], result.get("code")) for result in results],
                         [("rejected", "checksum_mismatch"), ("rejected", "not_found"), ("rejected", "bad_base_revision"), ("applied", None)])
        self.assertEqual(Show.objects.count(), 1)

        # Lot mal formé, vide ou sans clé d'idempotence : refusé en bloc.
        self.assertProblem(self.station.post(self.operations, {"operations": []}), 400, "validation_error")
        self.assertProblem(self.station.post(self.operations, {"operations": [{"id": "x"}]}), 400, "validation_error")
        body = json.dumps({"operations": [good]}).encode()
        response = self.client.post(self.operations, data=body, content_type="application/json", **self.station.headers("POST", self.operations, body))
        self.assertProblem(response, 400, "idempotency_key_required")

    def test_no_live_command_exists_on_the_cloud_side(self):
        for path in ("show.next", "output.black", "commands", "live"):
            self.assertProblem(self.station.get(f"/api/v1/organizations/{self.org.id}/{path}"), 404, "not_found")
