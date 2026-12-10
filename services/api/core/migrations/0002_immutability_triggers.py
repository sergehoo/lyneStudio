"""Garanties tenues par PostgreSQL lui-même, quel que soit le code qui écrit.

- Une révision de service publiée ne se modifie ni ne se supprime.
- Le journal d'audit est en ajout seul.

Seule exception aux modifications : l'effacement de la référence à un auteur
(compte ou poste supprimé), qui ne change pas le contenu consigné. Les
suppressions ne passent que si la session a posé `lyne.allow_purge = on`,
réservé à une future purge encadrée (suppression d'organisation, durée de
conservation) : aucun point d'entrée de l'API ne le fait.
"""
from django.db import migrations

FORWARD = """
CREATE FUNCTION lyne_protect_show_revision() RETURNS trigger AS $$
BEGIN
    IF TG_OP = 'DELETE' THEN
        IF current_setting('lyne.allow_purge', true) = 'on' THEN
            RETURN OLD;
        END IF;
        RAISE EXCEPTION 'révision publiée : suppression interdite';
    END IF;
    IF NEW.id = OLD.id AND NEW.show_id = OLD.show_id AND NEW.number = OLD.number AND NEW.manifest = OLD.manifest
       AND NEW.checksum = OLD.checksum AND NEW.parent_id IS NOT DISTINCT FROM OLD.parent_id AND NEW.created_at = OLD.created_at
       AND (NEW.author_id IS NULL OR NEW.author_id = OLD.author_id)
       AND (NEW.author_installation_id IS NULL OR NEW.author_installation_id = OLD.author_installation_id) THEN
        RETURN NEW;
    END IF;
    RAISE EXCEPTION 'révision publiée : modification interdite';
END;
$$ LANGUAGE plpgsql;

CREATE TRIGGER lyne_show_revision_immutable BEFORE UPDATE OR DELETE ON core_showrevision
    FOR EACH ROW EXECUTE FUNCTION lyne_protect_show_revision();

CREATE FUNCTION lyne_protect_audit_event() RETURNS trigger AS $$
BEGIN
    IF TG_OP = 'DELETE' THEN
        IF current_setting('lyne.allow_purge', true) = 'on' THEN
            RETURN OLD;
        END IF;
        RAISE EXCEPTION 'journal d''audit : suppression interdite';
    END IF;
    IF NEW.id = OLD.id AND NEW.organization_id IS NOT DISTINCT FROM OLD.organization_id AND NEW.action = OLD.action
       AND NEW.resource_type = OLD.resource_type AND NEW.resource_id = OLD.resource_id AND NEW.outcome = OLD.outcome
       AND NEW.metadata = OLD.metadata AND NEW.created_at = OLD.created_at
       AND (NEW.actor_user_id IS NULL OR NEW.actor_user_id = OLD.actor_user_id)
       AND (NEW.actor_installation_id IS NULL OR NEW.actor_installation_id = OLD.actor_installation_id) THEN
        RETURN NEW;
    END IF;
    RAISE EXCEPTION 'journal d''audit : modification interdite';
END;
$$ LANGUAGE plpgsql;

CREATE TRIGGER lyne_audit_event_append_only BEFORE UPDATE OR DELETE ON core_auditevent
    FOR EACH ROW EXECUTE FUNCTION lyne_protect_audit_event();
"""

REVERSE = """
DROP TRIGGER lyne_audit_event_append_only ON core_auditevent;
DROP FUNCTION lyne_protect_audit_event();
DROP TRIGGER lyne_show_revision_immutable ON core_showrevision;
DROP FUNCTION lyne_protect_show_revision();
"""


class Migration(migrations.Migration):
    dependencies = [("core", "0001_initial")]
    operations = [migrations.RunSQL(FORWARD, REVERSE)]
