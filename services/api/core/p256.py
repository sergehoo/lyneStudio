"""Contrôles de forme d'une clé publique P-256 (données publiques uniquement).

Ce module ne fait AUCUNE opération cryptographique : il vérifie seulement
qu'une clé publique reçue est bien un point de la courbe, et en calcule
l'empreinte. La vérification des signatures est confiée à une bibliothèque
éprouvée (voir signatures.py).
"""
import base64
import hashlib

# Paramètres publics de la courbe NIST P-256 (FIPS 186-4).
P = 0xFFFFFFFF00000001000000000000000000000000FFFFFFFFFFFFFFFFFFFFFFFF
B = 0x5AC635D8AA3A93E7B3EBBD55769886BC651D06B0CC53B0F63BCE3C3E27D2604B


def decode_base64url(value: str) -> bytes:
    try:
        return base64.urlsafe_b64decode(value + "=" * (-len(value) % 4))
    except (ValueError, TypeError):
        return b""


def encode_base64url(data: bytes) -> str:
    return base64.urlsafe_b64encode(data).rstrip(b"=").decode("ascii")


def is_valid_public_key(raw: bytes) -> bool:
    """Point non compressé X9.63 (0x04 ‖ X ‖ Y) situé sur la courbe."""
    if len(raw) != 65 or raw[0] != 0x04:
        return False
    x = int.from_bytes(raw[1:33], "big")
    y = int.from_bytes(raw[33:], "big")
    if x >= P or y >= P:
        return False
    return (y * y - (x * x * x - 3 * x + B)) % P == 0


def fingerprint(raw: bytes) -> str:
    return hashlib.sha256(raw).hexdigest()
