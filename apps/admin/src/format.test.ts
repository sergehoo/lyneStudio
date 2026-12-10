// Mise en forme et règles d'affichage par rôle.

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { actionLabel, actorLabel, auditDetails, formatBytes, formatDateTime, shortFingerprint, slugOf } from './format.ts';
import { assignableRoles, can, canManageMember, whyNot } from './permissions.ts';
import { parseRoute, routeTo } from './router.ts';
import type { MembershipSummary, Permission, Role } from './types.ts';

function member(role: Role, permissions: Permission[], status: MembershipSummary['status'] = 'active'): MembershipSummary {
  return { id: 'm', organization_id: 'org', name: 'Assemblée', slug: 'assemblee', role, status, permissions };
}

test('tailles, dates et empreintes se lisent sans calcul', () => {
  assert.equal(formatBytes(0), '0 o');
  assert.equal(formatBytes(1023), '1023 o');
  assert.equal(formatBytes(48000), '47 Ko');
  assert.equal(formatBytes(1536), '1,5 Ko');
  assert.equal(formatBytes(5 * 1024 * 1024), '5 Mo');
  assert.equal(formatBytes(Number.NaN), '—');
  assert.equal(formatDateTime(null), '—');
  assert.equal(formatDateTime('pas une date'), '—');
  assert.match(formatDateTime('2026-12-10T10:00:00Z'), /10 déc\. 2026/);
  assert.equal(shortFingerprint('4bec5198c499f372aabbccdd'), '4bec 5198 c499 f372');
});

test('le nom court proposé pour une organisation est acceptable par le serveur', () => {
  assert.equal(slugOf('Assemblée de la Colline'), 'assemblee-de-la-colline');
  assert.equal(slugOf('  Église — Saint-Élie !  '), 'eglise-saint-elie');
  assert.equal(slugOf('***'), '');
  assert.match(slugOf('Nom très long '.repeat(20)), /^[a-z0-9]+(-[a-z0-9]+)*$/);
  assert.ok(slugOf('Nom très long '.repeat(20)).length <= 50);
});

test('le journal se lit en français, sans identifiant technique brut', () => {
  assert.equal(actionLabel('installation.revoked'), 'Poste révoqué');
  assert.equal(actionLabel('action.inconnue'), 'action.inconnue');          // jamais masquée, faute de libellé
  assert.equal(actorLabel('user:alice@exemple.org'), 'alice@exemple.org');
  assert.equal(actorLabel('installation:Régie principale'), 'Poste « Régie principale »');
  assert.equal(actorLabel(''), '—');
  assert.equal(auditDetails('membership', 'a18dc7c1-0000', { role: 'editor' }), 'membre a18dc7c1 · rôle : éditeur');
  assert.equal(auditDetails('show', 'a5e82ac5-0000', { revision: 3 }), 'service a5e82ac5 · révision : 3');
  assert.equal(auditDetails('asset', '399164df-0000', { expected_size: 2048, received_size: 1024 }),
    'média 399164df · taille annoncée : 2 Ko · taille reçue : 1 Ko');
  assert.equal(auditDetails('', '', {}), '');
});

test('l\'interface ne propose que ce que le rôle permet', () => {
  const owner = member('owner', ['members.invite', 'members.manage', 'owners.manage']);
  const admin = member('admin', ['members.invite', 'members.manage']);
  const viewer = member('viewer', ['shows.read']);
  assert.deepEqual(assignableRoles(owner), ['owner', 'admin', 'editor', 'operator', 'viewer']);
  assert.deepEqual(assignableRoles(admin), ['admin', 'editor', 'operator', 'viewer']);   // seul un propriétaire nomme un propriétaire
  assert.deepEqual(assignableRoles(viewer), []);
  assert.equal(canManageMember(admin, 'owner'), false);
  assert.equal(canManageMember(admin, 'editor'), true);
  assert.equal(canManageMember(owner, 'owner'), true);
  assert.equal(canManageMember(viewer, 'viewer'), false);
  // Un membre suspendu ou seulement invité n'a aucun droit, quelles que soient les permissions annoncées.
  assert.equal(can(member('admin', ['members.manage'], 'suspended'), 'members.manage'), false);
  assert.equal(can(member('admin', ['members.manage'], 'invited'), 'members.manage'), false);
  assert.equal(can(null, 'shows.read'), false);
  assert.equal(whyNot(viewer, 'd\'ajouter des médias'), 'Votre rôle (Lecteur) ne permet pas d\'ajouter des médias.');
  assert.equal(whyNot(viewer, 'de révoquer un poste'), 'Votre rôle (Lecteur) ne permet pas de révoquer un poste.');
});

test('les adresses de l\'interface se relisent telles qu\'elles sont écrites', () => {
  assert.deepEqual(parseRoute(''), { orgId: null, section: 'services', itemId: null });
  assert.deepEqual(parseRoute('#/'), { orgId: null, section: 'services', itemId: null });
  assert.deepEqual(parseRoute('#/o/org-1/membres'), { orgId: 'org-1', section: 'membres', itemId: null });
  assert.deepEqual(parseRoute('#/o/org-1/services/show-9'), { orgId: 'org-1', section: 'services', itemId: 'show-9' });
  assert.deepEqual(parseRoute('#/o/org-1/rubrique-inconnue'), { orgId: 'org-1', section: 'services', itemId: null });
  assert.equal(routeTo('org-1', 'postes'), '#/o/org-1/postes');
  assert.equal(routeTo('org-1', 'services', 'show-9'), '#/o/org-1/services/show-9');
  assert.equal(routeTo(null), '#/');
  assert.deepEqual(parseRoute(routeTo('a/b c', 'journal')), { orgId: 'a/b c', section: 'journal', itemId: null });
});
