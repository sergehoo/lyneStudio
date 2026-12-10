// Types du contrat de l'API Lyne Admin v1 (docs/api/openapi.yaml), tels que
// l'interface les utilise.

export type Role = 'owner' | 'admin' | 'editor' | 'operator' | 'viewer';
export type MemberStatus = 'invited' | 'active' | 'suspended';

export type Permission =
  | 'shows.read' | 'shows.write'
  | 'assets.read' | 'assets.write'
  | 'members.read' | 'members.invite' | 'members.manage' | 'owners.manage'
  | 'devices.read' | 'devices.enroll' | 'devices.revoke'
  | 'org.settings.read' | 'org.settings.write'
  | 'audit.read';

export interface User {
  id: string;
  email: string;
  display_name: string;
  locale: string;
}

// Une organisation du compte connecté, avec son rôle et ce qu'il permet.
export interface MembershipSummary {
  id: string;
  organization_id: string;
  name: string;
  slug: string;
  role: Role;
  status: MemberStatus;
  permissions: Permission[];
}

export interface Me {
  user: User;
  organizations: MembershipSummary[];
  invitations: MembershipSummary[];
}

export interface Organization {
  id: string;
  name: string;
  slug: string;
  timezone: string;
  language: string;
  settings: Record<string, unknown>;
  status: string;
  created_at: string;
  updated_at: string;
}

export interface Member {
  id: string;
  email: string;
  display_name: string;
  role: Role;
  status: MemberStatus;
  invited_at: string | null;
  joined_at: string | null;
}

export interface ShowSummary {
  id: string;
  title: string;
  status: string;
  current_revision: number;
  created_at: string;
  updated_at: string;
}

export interface RevisionSummary {
  id: string;
  number: number;
  checksum: string;
  parent_number: number | null;
  author_email: string | null;
  author_installation: string | null;
  author_installation_name: string | null;
  created_at: string;
}

export interface Revision extends RevisionSummary {
  manifest: Record<string, unknown>;
}

export interface ShowDetail extends ShowSummary {
  revision: Revision | null;
}

export type RightsStatus = 'owned' | 'licensed' | 'public-domain' | 'unknown';

export interface Provenance {
  source?: string;
  license?: string;
  rights_status?: RightsStatus;
}

export interface Asset {
  id: string;
  kind: 'image' | 'video' | 'audio' | 'other';
  name: string;
  mime: string;
  size: number;
  sha256: string;
  provenance: Provenance;
  status: 'pending' | 'ready';
  revision: number;
  created_at: string;
  updated_at: string;
}

export interface Installation {
  id: string;
  name: string;
  platform: string;
  app_version: string;
  key_fingerprint: string;
  last_sync_at: string | null;
  revoked: boolean;
  revoked_at: string | null;
  created_at: string;
}

export interface AuditEvent {
  id: number;
  action: string;
  actor: string;
  resource_type: string;
  resource_id: string;
  outcome: string;
  metadata: Record<string, unknown>;
  created_at: string;
}

// Page d'une liste parcourue par curseur.
export interface Page<T> {
  results: T[];
  next: string | null;   // curseur de la page suivante, ou null
}

export interface AuditPage {
  events: AuditEvent[];
  next_cursor: number | null;
}

// Valeur lue avec son étiquette de version, à renvoyer telle quelle pour la modifier.
export interface Versioned<T> {
  value: T;
  etag: string;
}
