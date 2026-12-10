"""Stockage du contenu des médias.

Interface volontairement étroite, pour qu'un stockage objet compatible S3
puisse remplacer le disque local sans toucher aux vues. Seul le disque local
est réalisé à ce jour.
"""
import hashlib
from pathlib import Path

from django.conf import settings


class StoredObject:
    def __init__(self, size: int, sha256: str):
        self.size = size
        self.sha256 = sha256


class LocalDiskStorage:
    """Fichiers rangés par organisation, sous une clé qui ne vient jamais du client."""

    def __init__(self, root: Path | None = None):
        self.root = Path(root or settings.LYNE_MEDIA_ROOT)

    def _path(self, key: str) -> Path:
        path = (self.root / key).resolve()
        if self.root.resolve() not in path.parents:
            raise ValueError("clé de stockage hors du dossier des médias")
        return path

    def write(self, key: str, chunks, max_bytes: int) -> StoredObject:
        """Écrit le flux reçu ; s'arrête et efface si la taille annoncée est dépassée."""
        path = self._path(key)
        path.parent.mkdir(parents=True, exist_ok=True)
        digest = hashlib.sha256()
        size = 0
        partial = path.with_suffix(path.suffix + ".partiel")
        try:
            with partial.open("wb") as handle:
                for chunk in chunks:
                    size += len(chunk)
                    if size > max_bytes:
                        raise OverflowError("contenu plus volumineux qu'annoncé")
                    digest.update(chunk)
                    handle.write(chunk)
            partial.replace(path)
        finally:
            partial.unlink(missing_ok=True)
        return StoredObject(size, digest.hexdigest())

    def inspect(self, key: str) -> StoredObject | None:
        path = self._path(key)
        if not path.is_file():
            return None
        digest = hashlib.sha256()
        with path.open("rb") as handle:
            for chunk in iter(lambda: handle.read(1024 * 1024), b""):
                digest.update(chunk)
        return StoredObject(path.stat().st_size, digest.hexdigest())

    def open_read(self, key: str):
        """Ouvre le contenu en lecture binaire, pour un envoi en flux ; None s'il n'existe pas."""
        path = self._path(key)
        return path.open("rb") if path.is_file() else None

    def size(self, key: str) -> int | None:
        path = self._path(key)
        return path.stat().st_size if path.is_file() else None

    def delete(self, key: str) -> None:
        self._path(key).unlink(missing_ok=True)


def storage() -> LocalDiskStorage:
    return LocalDiskStorage()
