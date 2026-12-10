// Ce que l'interface montre ou grise selon le rôle. Ce n'est qu'un confort :
// le serveur contrôle chaque requête, quoi qu'affiche la page.

import type { MembershipSummary, Permission, Role } from './types.ts';

export const ROLE_LABELS: Record<Role, string> = {
  owner: 'Propriétaire',
  admin: 'Administrateur',
  editor: 'Éditeur',
  operator: 'Opérateur',
  viewer: 'Lecteur',
};

export const ROLE_HELP: Record<Role, string> = {
  owner: 'Tout, y compris nommer d\'autres propriétaires.',
  admin: 'Membres, postes, réglages, journal et contenus.',
  editor: 'Contenus : services et médias ; voit les membres et les postes.',
  operator: 'Lit les contenus ; voit les postes.',
  viewer: 'Lit les contenus seulement.',
};

export const ROLES: Role[] = ['owner', 'admin', 'editor', 'operator', 'viewer'];

export function can(membership: MembershipSummary | null | undefined, permission: Permission): boolean {
  return !!membership && membership.status === 'active' && membership.permissions.includes(permission);
}

// Rôles que ce membre peut attribuer : seul un propriétaire nomme un propriétaire.
export function assignableRoles(membership: MembershipSummary | null | undefined): Role[] {
  if (!can(membership, 'members.invite') && !can(membership, 'members.manage')) return [];
  return ROLES.filter((role) => role !== 'owner' || can(membership, 'owners.manage'));
}

// Peut-on agir sur ce membre-ci ? Un propriétaire ne se gère que par un propriétaire.
export function canManageMember(membership: MembershipSummary | null | undefined, targetRole: Role): boolean {
  if (!can(membership, 'members.manage')) return false;
  return targetRole !== 'owner' || can(membership, 'owners.manage');
}

// `action` est un groupe verbal complet, élision comprise : « d'ajouter des médias », « de gérer les membres ».
export function whyNot(membership: MembershipSummary | null | undefined, action: string): string {
  const role = membership ? ROLE_LABELS[membership.role] : 'inconnu';
  return `Votre rôle (${role}) ne permet pas ${action}.`;
}
