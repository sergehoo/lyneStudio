"""Données de DÉMONSTRATION pour essayer Lyne Admin en local.

    LYNE_DEBUG=1 MOT=… python manage.py seed_demo --password-env MOT

Crée une organisation fictive, un compte par rôle, quelques services au
contenu original, deux postes (dont un révoqué) et un petit média. Tous les
comptes partagent le mot de passe lu dans la variable d'environnement
indiquée : il n'est jamais passé en argument, ni affiché, ni écrit par
cette commande.

Refusée hors du mode développement : ces comptes ne doivent jamais exister
sur un serveur réel.
"""
import os
import struct
import uuid
import zlib
from datetime import timedelta

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric import ec
from django.conf import settings
from django.core.management.base import BaseCommand, CommandError
from django.db import transaction
from django.utils import timezone

from core import audit
from core.models import LibraryAsset, Membership, Organization, Show, ShowRevision, StudioInstallation, User, checksum_of
from core.p256 import encode_base64url, fingerprint
from core.storage import storage
from core.views import log_change

DOMAIN = "demo.exemple"
ACCOUNTS = [
    ("proprietaire", "Camille Propriétaire", Membership.Role.OWNER),
    ("admin", "Dominique Administrateur", Membership.Role.ADMIN),
    ("editeur", "Sacha Éditeur", Membership.Role.EDITOR),
    ("operateur", "Alex Opérateur", Membership.Role.OPERATOR),
    ("lecteur", "Charlie Lecteur", Membership.Role.VIEWER),
]


def _item(kind: str, title: str, slides: list[tuple[str, str]] | None = None, **extra) -> dict:
    return {
        "id": str(uuid.uuid4()), "kind": kind, "title": title, "notes": extra.pop("notes", ""), "themeId": "", "hidden": extra.pop("hidden", False),
        "durationSec": 0, "payload": extra,
        "slides": [{"id": str(uuid.uuid4()), "label": label, "content": {"objects": [{"type": "text", "text": text}]}, "notes": ""}
                   for label, text in (slides or [])],
    }


def _manifest(show_id, name: str, date: str, items: list[dict], notes: str = "") -> dict:
    return {"schema": 1, "id": str(show_id), "name": name, "date": date, "themeId": "", "notes": notes, "items": items}


def _song() -> dict:
    # Texte original, créé pour les essais (voir samples/chants/chant-exemple.txt).
    return _item("song", "Chant d'exemple — Lumière du matin", [
        ("Couplet 1", "Le jour se lève sur la ville\nLes rues s'éveillent doucement"),
        ("Refrain", "Lumière du matin\nÉclaire nos chemins"),
        ("Couplet 2", "Les voix se mêlent, graves et claires\nChacun retrouve son voisin"),
    ])


def _png() -> bytes:
    """Une image PNG grise de 16 × 16 pixels, fabriquée ici : aucun contenu emprunté."""
    def chunk(tag: bytes, data: bytes) -> bytes:
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    raw = b"".join(b"\x00" + bytes([90]) * 16 for _ in range(16))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 0, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")


class Command(BaseCommand):
    help = "Crée des données de démonstration (mode développement uniquement)."

    def add_arguments(self, parser):
        parser.add_argument("--password-env", required=True, metavar="VARIABLE",
                            help="Variable d'environnement qui porte le mot de passe commun des comptes de démonstration.")

    @transaction.atomic
    def handle(self, *args, **options):
        if not settings.DEBUG:
            raise CommandError("Les données de démonstration ne se créent qu'en mode développement (LYNE_DEBUG=1).")
        password = os.environ.get(options["password_env"], "")
        if len(password) < 12:
            raise CommandError(f"La variable {options['password_env']} doit porter un mot de passe d'au moins 12 caractères.")
        if Organization.objects.filter(slug="demonstration").exists():
            raise CommandError("Les données de démonstration existent déjà dans cette base.")

        organization = Organization.objects.create(name="Assemblée de démonstration", slug="demonstration")
        users = {}
        for local, name, role in ACCOUNTS:
            user = User.objects.create_user(f"{local}@{DOMAIN}", password, display_name=name)
            users[local] = user
            Membership.objects.create(organization=organization, user=user, role=role, status=Membership.Status.ACTIVE,
                                      joined_at=timezone.now())
        owner = users["proprietaire"]
        audit.record("organization.created", organization=organization, actor=owner, resource_type="organization", resource_id=organization.id)
        Membership.objects.create(organization=organization, invited_email=f"invitee@{DOMAIN}", role=Membership.Role.EDITOR,
                                  status=Membership.Status.INVITED, invited_by=owner, invited_at=timezone.now())

        # Une autre organisation, pour constater le cloisonnement ; elle invite le propriétaire de la première.
        elsewhere_owner = User.objects.create_user(f"ailleurs@{DOMAIN}", password, display_name="Morgan Ailleurs")
        elsewhere = Organization.objects.create(name="Autre assemblée (démonstration)", slug="autre-demonstration")
        Membership.objects.create(organization=elsewhere, user=elsewhere_owner, role=Membership.Role.OWNER,
                                  status=Membership.Status.ACTIVE, joined_at=timezone.now())
        Membership.objects.create(organization=elsewhere, invited_email=owner.email, role=Membership.Role.VIEWER,
                                  status=Membership.Status.INVITED, invited_by=elsewhere_owner, invited_at=timezone.now())
        hidden = Show.objects.create(organization=elsewhere, title="Service d'une autre organisation", created_by=elsewhere_owner)
        self._publish(hidden, _manifest(hidden.id, hidden.title, "2026-12-20", [_item("section", "Ne doit pas être visible ailleurs")]),
                      author=elsewhere_owner)

        # Deux postes, dont un révoqué. Seules des clés PUBLIQUES sont enregistrées ; les clés privées sont jetées.
        stations = []
        for name, revoked in (("Régie principale", False), ("Régie de secours", False), ("Ancien poste de la salle annexe", True)):
            raw = ec.generate_private_key(ec.SECP256R1()).public_key().public_bytes(
                serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint)
            station = StudioInstallation.objects.create(
                organization=organization, name=name, platform="macOS 27.2", app_version="0.1.0", public_key=encode_base64url(raw),
                key_fingerprint=fingerprint(raw), enrolled_by=users["admin"], last_sync_at=timezone.now() - timedelta(minutes=12),
                revoked_at=timezone.now() - timedelta(days=3) if revoked else None)
            stations.append(station)
            audit.record("installation.enrolled", organization=organization, actor=users["admin"], resource_type="installation",
                         resource_id=station.id, name=name)
            if revoked:
                audit.record("installation.revoked", organization=organization, actor=owner, resource_type="installation", resource_id=station.id)

        # Services : contenus originaux ou fictifs, dans le format que publie Lyne Studio.
        christmas = Show.objects.create(organization=organization, title="Culte de Noël — veillée", created_by=users["editeur"])
        first = [_item("section", "Accueil"), _item("countdown", "Compte à rebours 5:00", [("5:00", "Le culte commence bientôt")], seconds=300),
                 _item("section", "Louange"), _song()]
        self._publish(christmas, _manifest(christmas.id, christmas.title, "2026-12-24", first), author=users["editeur"])
        second = first + [_item("bible", "Passage d'exemple 1:1-3", [("1:1", "Texte fictif d'une traduction d'exemple.")], reference="Exemple 1:1-3"),
                          _item("announcement", "Repas partagé", [("Annonce", "Repas partagé après le culte, salle du bas.")])]
        self._publish(christmas, _manifest(christmas.id, christmas.title, "2026-12-24", second, notes="Répétition jeudi à 19 h."),
                      installation=stations[0])
        third = second + [_item("media", "Vidéo de vœux", [("Vidéo", "")], hidden=True)]
        self._publish(christmas, _manifest(christmas.id, christmas.title, "2026-12-24", third, notes="Répétition jeudi à 19 h."),
                      installation=stations[1])

        sunday = Show.objects.create(organization=organization, title="Culte du dimanche", created_by=users["editeur"])
        self._publish(sunday, _manifest(sunday.id, sunday.title, "2026-12-13", [_item("section", "Accueil"), _song(),
                                                                               _item("free", "Message", [("Titre", "Un mot d'encouragement")])]),
                      installation=stations[0])

        youth = Show.objects.create(organization=organization, title="Soirée jeunesse", created_by=users["editeur"])
        self._publish(youth, _manifest(youth.id, youth.title, "", [_item("announcement", "Bienvenue", [("Annonce", "Bienvenue à tous")])]),
                      author=users["editeur"])

        # Un petit média, écrit par le même chemin que les téléversements.
        content = _png()
        asset = LibraryAsset.objects.create(organization=organization, created_by=users["editeur"], kind="image", name="fond-gris.png",
                                            mime="image/png", size=len(content), sha256="", status=LibraryAsset.Status.READY,
                                            provenance={"source": "Image fabriquée pour la démonstration", "rights_status": "owned"})
        asset.storage_key = f"{organization.id}/{asset.id}"
        stored = storage().write(asset.storage_key, iter([content]), max_bytes=len(content))
        asset.sha256 = stored.sha256
        asset.save(update_fields=["storage_key", "sha256"])
        log_change(organization, "asset", asset.id, asset.revision, "created")
        audit.record("asset.ready", organization=organization, actor=users["editeur"], resource_type="asset", resource_id=asset.id)

        self.stdout.write(self.style.SUCCESS(
            "Données de démonstration créées : organisation « Assemblée de démonstration », comptes "
            + ", ".join(f"{local}@{DOMAIN}" for local, _, _ in ACCOUNTS) + f" et ailleurs@{DOMAIN}."))

    def _publish(self, show: Show, manifest: dict, *, author=None, installation=None) -> ShowRevision:
        parent = show.revisions.filter(number=show.current_revision_number).first()
        revision = ShowRevision.objects.create(show=show, number=show.current_revision_number + 1, manifest=manifest,
                                               checksum=checksum_of(manifest), parent=parent, author=author, author_installation=installation)
        show.current_revision_number = revision.number
        show.status = Show.Status.PUBLISHED
        show.save()
        log_change(show.organization, "show", show.id, revision.number, "revised" if revision.number > 1 else "created")
        if installation is not None:
            audit.record("sync.applied", organization=show.organization, actor=installation, resource_type="show",
                         resource_id=show.id, revision=revision.number)
        else:
            audit.record("show.revised" if revision.number > 1 else "show.created", organization=show.organization, actor=author,
                         resource_type="show", resource_id=show.id, revision=revision.number)
        return revision
