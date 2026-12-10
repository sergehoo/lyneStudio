"""Le contrat OpenAPI est généré depuis le code et décrit bien les points d'entrée."""
from .base import ApiTestCase


class OpenApiTests(ApiTestCase):
    def test_schema_describes_the_v1_contract(self):
        response = self.client.get("/api/v1/schema", HTTP_ACCEPT="application/json")
        self.assertEqual(response.status_code, 200)
        schema = response.json()
        self.assertTrue(schema["openapi"].startswith("3."))
        paths = schema["paths"]
        for path in ("/api/v1/me", "/api/v1/organizations", "/api/v1/organizations/{org_id}",
                     "/api/v1/organizations/{org_id}/members", "/api/v1/organizations/{org_id}/members/{member_id}",
                     "/api/v1/organizations/{org_id}/shows", "/api/v1/organizations/{org_id}/shows/{show_id}",
                     "/api/v1/organizations/{org_id}/shows/{show_id}/revisions", "/api/v1/organizations/{org_id}/assets",
                     "/api/v1/organizations/{org_id}/assets/uploads", "/api/v1/organizations/{org_id}/assets/{asset_id}/complete",
                     "/api/v1/organizations/{org_id}/installations", "/api/v1/organizations/{org_id}/installations/{installation_id}",
                     "/api/v1/organizations/{org_id}/audit"):
            self.assertIn(path, paths)
        revision = paths["/api/v1/organizations/{org_id}/shows/{show_id}/revisions"]["post"]
        headers = {parameter["name"] for parameter in revision["parameters"] if parameter["in"] == "header"}
        self.assertEqual(headers, {"Idempotency-Key", "If-Match"})
        self.assertIn("409", revision["responses"])
        # Aucune commande de direct n'est exposée par le cloud.
        joined = " ".join(paths)
        for forbidden in ("next", "black", "safety", "live", "command"):
            self.assertNotIn(forbidden, joined)
