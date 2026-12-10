"""Description, dans le contrat OpenAPI, de l'authentification des postes par requête signée."""
from drf_spectacular.extensions import OpenApiAuthenticationExtension


class InstallationSignatureScheme(OpenApiAuthenticationExtension):
    target_class = "core.installation_auth.InstallationSignatureAuthentication"
    name = "signatureDuPoste"

    def get_security_definition(self, auto_schema):
        return {
            "type": "apiKey",
            "in": "header",
            "name": "X-Lyne-Signature",
            "description": (
                "Signature ECDSA P-256 / SHA-256 (r ‖ s en base64url) de la requête par la clé privée du poste, accompagnée "
                "de X-Lyne-Installation, X-Lyne-Timestamp et X-Lyne-Nonce. Message signé, lignes séparées par un saut de "
                "ligne : « lyne-sync-v1 », identifiant du poste, méthode, chemin avec sa chaîne de requête, date, aléa, "
                "SHA-256 hexadécimal du corps."
            ),
        }
