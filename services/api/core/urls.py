"""Adresses de l'API v1 (sous /api/v1/)."""
from django.urls import path
from drf_spectacular.views import SpectacularAPIView

from . import sync, views

urlpatterns = [
    path("schema", SpectacularAPIView.as_view(), name="schema"),
    # Session
    path("auth/csrf", views.CsrfView.as_view(), name="csrf"),
    path("auth/login", views.LoginView.as_view(), name="login"),
    path("auth/logout", views.LogoutView.as_view(), name="logout"),
    path("me", views.MeView.as_view(), name="me"),
    path("invitations/<uuid:membership_id>/accept", views.InvitationAcceptView.as_view(), name="invitation-accept"),
    # Organisations et membres
    path("organizations", views.OrganizationListView.as_view(), name="organizations"),
    path("organizations/<uuid:org_id>", views.OrganizationDetailView.as_view(), name="organization"),
    path("organizations/<uuid:org_id>/members", views.MemberListView.as_view(), name="members"),
    path("organizations/<uuid:org_id>/members/<uuid:member_id>", views.MemberDetailView.as_view(), name="member"),
    # Services
    path("organizations/<uuid:org_id>/shows", views.ShowListView.as_view(), name="shows"),
    path("organizations/<uuid:org_id>/shows/<uuid:show_id>", views.ShowDetailView.as_view(), name="show"),
    path("organizations/<uuid:org_id>/shows/<uuid:show_id>/revisions", views.ShowRevisionView.as_view(), name="show-revisions"),
    path("organizations/<uuid:org_id>/shows/<uuid:show_id>/revisions/<int:number>", views.ShowRevisionDetailView.as_view(),
         name="show-revision"),
    # Médias
    path("organizations/<uuid:org_id>/assets", views.AssetListView.as_view(), name="assets"),
    path("organizations/<uuid:org_id>/assets/uploads", views.AssetUploadView.as_view(), name="asset-uploads"),
    path("organizations/<uuid:org_id>/assets/<uuid:asset_id>/complete", views.AssetCompleteView.as_view(), name="asset-complete"),
    path("uploads/<uuid:intent_id>", views.UploadContentView.as_view(), name="upload-content"),
    # Synchronisation des postes (requêtes signées par la clé du poste)
    path("organizations/<uuid:org_id>/sync/changes", sync.SyncChangesView.as_view(), name="sync-changes"),
    path("organizations/<uuid:org_id>/sync/operations", sync.SyncOperationsView.as_view(), name="sync-operations"),
    path("organizations/<uuid:org_id>/sync/assets", sync.SyncAssetAnnounceView.as_view(), name="sync-assets"),
    path("organizations/<uuid:org_id>/sync/assets/<uuid:asset_id>", sync.SyncAssetDetailView.as_view(), name="sync-asset"),
    path("organizations/<uuid:org_id>/sync/assets/<uuid:asset_id>/complete", sync.SyncAssetCompleteView.as_view(), name="sync-asset-complete"),
    path("organizations/<uuid:org_id>/sync/assets/<uuid:asset_id>/content", sync.SyncAssetContentView.as_view(), name="sync-asset-content"),
    # Postes Lyne Studio
    path("organizations/<uuid:org_id>/installations", views.InstallationListView.as_view(), name="installations"),
    path("organizations/<uuid:org_id>/installations/<uuid:installation_id>", views.InstallationDetailView.as_view(), name="installation"),
    # Audit
    path("organizations/<uuid:org_id>/audit", views.AuditView.as_view(), name="audit"),
]
