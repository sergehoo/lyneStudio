"""Vérification des signatures ECDSA P-256 / SHA-256 des postes Lyne Studio.

Confiée à la bibliothèque `cryptography` : ce projet n'écrit aucune primitive
cryptographique. Mêmes formats que la liaison locale de Lyne Studio :
clé publique en point non compressé X9.63, signature r ‖ s sur 64 octets,
l'une et l'autre en base64url.
"""
from cryptography.exceptions import InvalidSignature
from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives.asymmetric.utils import encode_dss_signature

from .p256 import decode_base64url


def verify(public_key: str, message: bytes, signature: str) -> bool:
    """Vrai seulement si `signature` est celle de `message` par la clé privée correspondante."""
    raw_key = decode_base64url(public_key)
    raw_signature = decode_base64url(signature)
    if len(raw_key) != 65 or len(raw_signature) != 64:
        return False
    try:
        key = ec.EllipticCurvePublicKey.from_encoded_point(ec.SECP256R1(), raw_key)
        der = encode_dss_signature(int.from_bytes(raw_signature[:32], "big"), int.from_bytes(raw_signature[32:], "big"))
        key.verify(der, message, ec.ECDSA(hashes.SHA256()))
    except (InvalidSignature, ValueError):
        return False
    return True
