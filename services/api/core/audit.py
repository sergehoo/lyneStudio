"""Journal d'audit : ajout seul, métadonnées minimales."""
from .models import AuditEvent, Organization, StudioInstallation, User

_SENSITIVE = ("password", "secret", "token", "signature", "key", "cookie", "manifest", "payload", "content")


def _minimal(metadata: dict) -> dict:
    """Ne garde que des valeurs simples, et jamais un champ qui pourrait porter un secret ou un contenu."""
    clean = {}
    for name, value in metadata.items():
        if any(word in name.lower() for word in _SENSITIVE):
            continue
        if isinstance(value, (bool, int, float)) or value is None:
            clean[name] = value
        elif isinstance(value, str):
            clean[name] = value[:200]
    return clean


def record(action: str, *, organization: Organization | None = None, actor=None, resource_type: str = "", resource_id="",
           outcome: str = "ok", **metadata) -> AuditEvent:
    return AuditEvent.objects.create(
        organization=organization,
        actor_user=actor if isinstance(actor, User) else None,
        actor_installation=actor if isinstance(actor, StudioInstallation) else None,
        action=action,
        resource_type=resource_type,
        resource_id=str(resource_id) if resource_id else "",
        outcome=outcome,
        metadata=_minimal(metadata),
    )
