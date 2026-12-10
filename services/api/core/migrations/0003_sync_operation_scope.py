"""L'identifiant d'une opération de synchronisation devient propre à son organisation.

Il était la clé primaire de la table, donc unique pour toutes les
organisations : un poste pouvait apprendre qu'un identifiant avait déjà servi
ailleurs. Il est désormais unique par organisation.
"""
import uuid

from django.db import migrations, models


def keep_known_operations(apps, schema_editor):
    SyncOperation = apps.get_model("core", "SyncOperation")
    for operation in SyncOperation.objects.all():
        operation.operation_id = operation.id
        operation.save(update_fields=["operation_id"])


class Migration(migrations.Migration):
    dependencies = [("core", "0002_immutability_triggers")]

    operations = [
        migrations.AddField(model_name="syncoperation", name="operation_id", field=models.UUIDField(null=True)),
        migrations.RunPython(keep_known_operations, migrations.RunPython.noop),
        migrations.AlterField(model_name="syncoperation", name="operation_id", field=models.UUIDField()),
        migrations.AlterField(model_name="syncoperation", name="id",
                              field=models.UUIDField(default=uuid.uuid4, editable=False, primary_key=True, serialize=False)),
        migrations.AddConstraint(model_name="syncoperation", constraint=models.UniqueConstraint(
            fields=("organization", "operation_id"), name="one_result_per_sync_operation")),
    ]
