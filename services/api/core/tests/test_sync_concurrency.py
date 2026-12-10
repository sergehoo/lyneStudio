"""Synchronisation sous accès simultanés : de vraies transactions concurrentes sur PostgreSQL."""
import threading
import uuid

from django.db import connections, transaction
from django.test import TransactionTestCase

from core import locks
from core.models import Membership, Organization, Show, ShowRevision, User

from .base import PASSWORD, SecureClient
from .test_sync import Station, operation


def in_thread(function, *args):
    """Lance `function` dans un fil qui rend sa connexion à la base en sortant."""
    box = {}

    def run():
        try:
            box["value"] = function(*args)
        except BaseException as error:  # rapportée par le fil principal
            box["error"] = error
        finally:
            connections.close_all()

    thread = threading.Thread(target=run)
    thread.box = box
    thread.start()
    return thread


def result_of(thread, timeout=30):
    thread.join(timeout)
    if thread.is_alive():
        raise AssertionError("La requête n'a pas abouti dans le délai.")
    if "error" in thread.box:
        raise thread.box["error"]
    return thread.box["value"]


class SyncConcurrencyTests(TransactionTestCase):
    def setUp(self):
        owner = User.objects.create_user("alice@exemple.org", PASSWORD)
        self.org = Organization.objects.create(name="Assemblée", slug="assemblee")
        Membership.objects.create(organization=self.org, user=owner, role=Membership.Role.OWNER, status=Membership.Status.ACTIVE)
        self.client = SecureClient()
        self.station = Station(self, self.org, "Régie principale")
        self.second = Station(self, self.org, "Régie de secours")
        self.changes = f"/api/v1/organizations/{self.org.id}/sync/changes"
        self.operations = f"/api/v1/organizations/{self.org.id}/sync/operations"

    def push(self, station, payload, key=None):
        return station.post(self.operations, payload, key=key, client=SecureClient())

    def test_two_stations_revising_the_same_base_at_once(self):
        show_id = uuid.uuid4()
        self.assertEqual(self.push(self.station, {"operations": [operation(show_id, "create", 0, {"v": 1})]}).status_code, 200)

        for attempt in range(2, 7):  # cinq courses de suite, chacune au-dessus de la révision précédente
            base = attempt - 1
            start = threading.Barrier(2)

            def race(station, author):
                start.wait(10)
                return self.push(station, {"operations": [operation(show_id, "revise", base, {"v": attempt, "par": author})]})

            answers = [result_of(thread) for thread in (in_thread(race, self.station, "principale"), in_thread(race, self.second, "secours"))]
            self.assertEqual(sorted(answer.status_code for answer in answers), [200, 409], [answer.content[:200] for answer in answers])
            loser = next(answer for answer in answers if answer.status_code == 409).json()
            self.assertEqual((loser["code"], loser["current_revision"], loser["submitted_base_revision"]), ("revision_conflict", attempt, base))
            winner = next(answer for answer in answers if answer.status_code == 200).json()["results"][0]
            # La révision gardée est entière et c'est celle du gagnant : rien n'a été mélangé ni écrasé.
            kept = ShowRevision.objects.get(show_id=show_id, number=attempt)
            self.assertEqual(kept.checksum, winner["checksum"])
            self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), attempt)

    def test_the_same_batch_sent_several_times_at_once_is_applied_once(self):
        show_id = uuid.uuid4()
        payload = {"operations": [operation(show_id, "create", 0, {"v": 1}), operation(show_id, "revise", 1, {"v": 2})]}
        start = threading.Barrier(4)

        def send():
            start.wait(10)
            return self.push(self.station, payload, key="file-rejouee")

        answers = [result_of(thread) for thread in [in_thread(send) for _ in range(4)]]
        self.assertEqual([answer.status_code for answer in answers], [200] * 4, [answer.content[:200] for answer in answers])
        for answer in answers:
            self.assertEqual([result["result"] for result in answer.json()["results"]], ["applied", "applied"])
        self.assertEqual(sum(1 for answer in answers if answer.get("Idempotent-Replay") == "true"), 3)
        self.assertEqual(ShowRevision.objects.filter(show_id=show_id).count(), 2)
        self.assertEqual(Show.objects.count(), 1)

    def test_writes_of_one_organization_wait_for_each_other_and_not_for_others(self):
        other = Organization.objects.create(name="Autre assemblée", slug="autre")
        elsewhere = Station(self, other, "Régie d'ailleurs")
        holding, release = threading.Event(), threading.Event()

        def hold_the_feed():
            with transaction.atomic():
                locks.hold_changes(self.org)
                holding.set()
                release.wait(20)

        holder = in_thread(hold_the_feed)
        self.assertTrue(holding.wait(10))
        try:
            blocked = in_thread(self.push, self.station, {"operations": [operation(uuid.uuid4(), "create", 0, {"v": 1})]})
            # Une autre organisation n'attend pas.
            free = elsewhere.post(f"/api/v1/organizations/{other.id}/sync/operations",
                                  {"operations": [operation(uuid.uuid4(), "create", 0, {"v": 1})]}, client=SecureClient())
            self.assertEqual(free.status_code, 200, free.content[:200])
            # Lire le fil n'attend pas non plus.
            self.assertEqual(self.second.get(self.changes, client=SecureClient()).json()["changes"], [])
            blocked.join(0.8)
            self.assertTrue(blocked.is_alive(), "L'écriture aurait dû attendre la fin de l'écriture en cours.")
        finally:
            release.set()
        result_of(holder)
        self.assertEqual(result_of(blocked).json()["results"][0]["result"], "applied")

    def test_a_reader_following_the_feed_misses_nothing_while_stations_write(self):
        writers = [self.station, self.second, Station(self, self.org, "Troisième régie")]
        reader = Station(self, self.org, "Poste lecteur")
        done = threading.Event()

        def write(station):
            statuses = []
            for _ in range(8):
                statuses.append(self.push(station, {"operations": [operation(uuid.uuid4(), "create", 0, {"v": 1})]}).status_code)
            return statuses

        def follow():
            client, cursor, seen = SecureClient(), 0, []
            while True:
                finished = done.is_set()
                page = reader.get(f"{self.changes}?cursor={cursor}&limit=5", client=client).json()
                seen += [change["seq"] for change in page["changes"]]
                cursor = page["next_cursor"]
                if finished and not page["has_more"] and not page["changes"]:
                    return seen

        follower = in_thread(follow)
        for statuses in [result_of(thread) for thread in [in_thread(write, station) for station in writers]]:
            self.assertEqual(statuses, [200] * 8)
        done.set()
        seen = result_of(follower)

        everything = []
        cursor = 0
        while True:
            page = reader.get(f"{self.changes}?cursor={cursor}&limit=100").json()
            everything += [change["seq"] for change in page["changes"]]
            cursor = page["next_cursor"]
            if not page["has_more"]:
                break
        self.assertEqual(len(everything), 24)
        self.assertEqual(seen, everything)  # même suite, dans le même ordre : aucun changement sauté
        self.assertEqual(seen, sorted(set(seen)))
