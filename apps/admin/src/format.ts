// Mise en forme pour l'affichage : dates, tailles, libellés.

import type { Asset, MemberStatus, RightsStatus } from './types.ts';

const dateTime = new Intl.DateTimeFormat('fr-FR', { dateStyle: 'medium', timeStyle: 'short' });
const dateOnly = new Intl.DateTimeFormat('fr-FR', { dateStyle: 'long' });

export function formatDateTime(iso: string | null | undefined): string {
  if (!iso) return '—';
  const date = new Date(iso);
  return Number.isNaN(date.getTime()) ? '—' : dateTime.format(date);
}

export function formatDate(iso: string | null | undefined): string {
  if (!iso) return '';
  const date = new Date(iso);
  return Number.isNaN(date.getTime()) ? '' : dateOnly.format(date);
}

export function formatBytes(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes < 0) return '—';
  if (bytes < 1024) return `${bytes} o`;
  const units = ['Ko', 'Mo', 'Go', 'To'];
  let value = bytes / 1024;
  let unit = 0;
  while (value >= 1024 && unit < units.length - 1) {
    value /= 1024;
    unit += 1;
  }
  return `${value.toLocaleString('fr-FR', { maximumFractionDigits: value < 10 ? 1 : 0 })} ${units[unit]}`;
}

export const MEMBER_STATUS_LABELS: Record<MemberStatus, string> = {
  invited: 'Invité, en attente',
  active: 'Actif',
  suspended: 'Suspendu',
};

export const ASSET_KIND_LABELS: Record<Asset['kind'], string> = {
  image: 'Image',
  video: 'Vidéo',
  audio: 'Audio',
  other: 'Autre',
};

export const RIGHTS_LABELS: Record<RightsStatus, string> = {
  owned: 'Contenu de l\'organisation',
  licensed: 'Sous licence ou autorisation',
  'public-domain': 'Domaine public',
  unknown: 'Droits non précisés',
};

export const ITEM_KIND_LABELS: Record<string, string> = {
  section: 'Section',
  song: 'Chant',
  bible: 'Passage biblique',
  announcement: 'Annonce',
  media: 'Média',
  countdown: 'Compte à rebours',
  free: 'Libre',
};

const ACTION_LABELS: Record<string, string> = {
  'auth.login': 'Connexion',
  'organization.created': 'Organisation créée',
  'organization.updated': 'Réglages de l\'organisation modifiés',
  'member.invited': 'Membre invité',
  'member.joined': 'Invitation acceptée',
  'member.updated': 'Membre modifié',
  'member.removed': 'Membre retiré',
  'show.created': 'Service créé',
  'show.revised': 'Révision publiée',
  'show.revision_conflict': 'Conflit de révision',
  'asset.upload_started': 'Téléversement annoncé',
  'asset.upload_rejected': 'Téléversement rejeté',
  'asset.ready': 'Média disponible',
  'installation.enrolled': 'Poste inscrit',
  'installation.revoked': 'Poste révoqué',
  'sync.applied': 'Publication d\'un poste appliquée',
  'sync.conflict': 'Publication d\'un poste en conflit',
};

export function actionLabel(action: string): string {
  return ACTION_LABELS[action] ?? action;
}

const OUTCOME_LABELS: Record<string, string> = {
  ok: 'réussi',
  refused: 'refusé',
  rejected: 'rejeté',
  conflict: 'conflit',
};

export function outcomeLabel(outcome: string): string {
  return OUTCOME_LABELS[outcome] ?? outcome;
}

const RESOURCE_LABELS: Record<string, string> = {
  organization: 'organisation',
  membership: 'membre',
  show: 'service',
  asset: 'média',
  installation: 'poste',
};

const DETAIL_LABELS: Record<string, string> = {
  role: 'rôle',
  revision: 'révision',
  base_revision: 'révision de départ',
  current_revision: 'révision courante',
  name: 'nom',
  size: 'taille',
  expected_size: 'taille annoncée',
  received_size: 'taille reçue',
  mime: 'type',
  fields: 'champs modifiés',
  status: 'état',
};

const ROLE_WORDS: Record<string, string> = {
  owner: 'propriétaire', admin: 'administrateur', editor: 'éditeur', operator: 'opérateur', viewer: 'lecteur',
};

// Détails d'un événement du journal, en clair : ce sur quoi il porte, puis ses précisions.
export function auditDetails(resourceType: string, resourceId: string, metadata: Record<string, unknown>): string {
  const parts: string[] = [];
  if (resourceType) parts.push(`${RESOURCE_LABELS[resourceType] ?? resourceType} ${resourceId.slice(0, 8)}`);
  for (const [key, value] of Object.entries(metadata)) {
    let shown = String(value);
    if (key === 'role') shown = ROLE_WORDS[shown] ?? shown;
    if (key.endsWith('size') && typeof value === 'number') shown = formatBytes(value);
    parts.push(`${DETAIL_LABELS[key] ?? key} : ${shown}`);
  }
  return parts.join(' · ');
}

// « user:alice@exemple.org » ou « installation:Régie principale », tels que le journal les écrit.
export function actorLabel(actor: string): string {
  if (actor.startsWith('user:')) return actor.slice(5);
  if (actor.startsWith('installation:')) return `Poste « ${actor.slice(13)} »`;
  return actor || '—';
}

export function shortFingerprint(fingerprint: string): string {
  const head = fingerprint.slice(0, 16);
  return (head.match(/.{1,4}/g) ?? []).join(' ');
}

// Nom court proposé pour une organisation : minuscules, chiffres et tirets.
export function slugOf(name: string): string {
  return name
    .normalize('NFD')
    .replace(/[̀-ͯ]/g, '')
    .toLowerCase()
    .replace(/[^a-z0-9]+/g, '-')
    .replace(/^-+|-+$/g, '')
    .slice(0, 50);
}
