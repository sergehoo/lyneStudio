// Bout en bout : le client de l'interface Lyne Admin, tel que les écrans
// l'utilisent, contre la vraie API (Django + PostgreSQL) et ses données de
// démonstration. Lancé par tools/admin-e2e.sh ; sans lui, « non essayé ».
//
// Chaque « navigateur » ci-dessous a son propre pot de cookies, comme une
// vraie session, et envoie l'en-tête Origin qu'un navigateur ajouterait.

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { AdminApi, ApiError } from '../src/api.ts';
import type { FetchLike } from '../src/api.ts';
import { assignableRoles, can, canManageMember } from '../src/permissions.ts';
import type { MembershipSummary, Role } from '../src/types.ts';

const BASE = process.env.LYNE_E2E_API_URL ?? '';
const PASSWORD = process.env.LYNE_E2E_PASSWORD ?? '';
const available = BASE !== '' && PASSWORD !== '';
const skip = available ? false : 'API d\'essai non fournie (lancez tools/admin-e2e.sh) : non essayé';

type Jar = Map<string, string>;

interface Session {
  api: AdminApi;
  jar: Jar;
  lost: () => number;
  cookieNames: () => string[];
}

// `jar` fourni : même session qu'un autre « onglet », avec d'autres réglages du client.
function browser(options: { digest?: (bytes: ArrayBuffer) => Promise<string> } = {}, jar: Jar = new Map()): Session {
  let lost = 0;
  const send: FetchLike = async (url, init) => {
    const headers = new Headers(init.headers as Record<string, string>);
    const withCookies = init.credentials !== 'omit';
    if (withCookies && jar.size > 0) headers.set('Cookie', [...jar].map(([name, value]) => `${name}=${value}`).join('; '));
    if (init.method && init.method !== 'GET') headers.set('Origin', new URL(BASE).origin);
    const response = await fetch(new URL(url, BASE), { ...init, headers, redirect: 'manual' });
    if (withCookies) {
      for (const line of response.headers.getSetCookie()) {
        const [pair = '', ...attributes] = line.split(';');
        const name = pair.slice(0, pair.indexOf('=')).trim();
        const value = pair.slice(pair.indexOf('=') + 1).trim();
        const expired = value === '' || value === '""' || attributes.some((attribute) => /^\s*max-age=0\s*$/i.test(attribute));
        if (expired) jar.delete(name);
        else jar.set(name, value);
      }
    }
    return response;
  };
  return { api: new AdminApi(send, { onSessionLost: () => { lost += 1; }, ...options }), jar, lost: () => lost, cookieNames: () => [...jar.keys()] };
}

// Une session par compte pour tout le parcours, comme un navigateur resté ouvert : le serveur limite
// les connexions à dix par minute, et se reconnecter à chaque étape s'y heurterait (constaté).
const sessions = new Map<string, Session>();

async function signedIn(local: string) {
  let session = sessions.get(local);
  if (!session) {
    session = browser();
    await session.api.login(`${local}@demo.exemple`, PASSWORD);
    sessions.set(local, session);
  }
  const me = await session.api.me();
  assert.ok(me, `${local} devrait être connecté`);
  return { ...session, me };
}

function membershipOf(me: { organizations: MembershipSummary[] }, slug: string): MembershipSummary {
  const membership = me.organizations.find((entry) => entry.slug === slug);
  assert.ok(membership, `appartenance à ${slug} attendue`);
  return membership;
}

async function refused(promise: Promise<unknown>, status: number, code: string): Promise<ApiError> {
  try {
    await promise;
  } catch (error) {
    assert.ok(error instanceof ApiError, `ApiError attendue, reçu ${String(error)}`);
    assert.equal(error.status, status, error.detail);
    assert.equal(error.code, code);
    return error;
  }
  assert.fail(`un refus ${status} ${code} était attendu`);
}

test('sans session, rien n\'est lisible ; un mauvais mot de passe est refusé sans rien révéler', { skip }, async () => {
  const anonymous = browser();
  assert.equal(await anonymous.api.me(), null);
  await refused(anonymous.api.login('proprietaire@demo.exemple', 'pas-le-bon-mot-de-passe'), 401, 'invalid_credentials');
  const unknown = await refused(anonymous.api.login('inconnu@demo.exemple', 'pas-le-bon-mot-de-passe'), 401, 'invalid_credentials');
  assert.match(unknown.detail, /incorrect/);
  assert.equal(await anonymous.api.me(), null);
  assert.equal(anonymous.lost(), 0);
});

test('le propriétaire voit son organisation, ses services et leur historique', { skip }, async () => {
  const owner = await signedIn('proprietaire');
  assert.ok(owner.cookieNames().includes('sessionid'));
  const membership = membershipOf(owner.me, 'demonstration');
  assert.equal(membership.role, 'owner');
  assert.ok(can(membership, 'owners.manage') && can(membership, 'audit.read'));
  // Une invitation d'une autre organisation l'attend, sans lui donner aucun accès.
  assert.equal(owner.me.invitations.length, 1);
  assert.equal(owner.me.organizations.length, 1);
  const org = membership.organization_id;

  const shows = await owner.api.shows(org);
  assert.deepEqual(shows.results.map((show) => show.title).sort(), ['Culte de Noël — veillée', 'Culte du dimanche', 'Soirée jeunesse']);
  // Pagination réelle : une page d'un élément, puis la suite par curseur, sans doublon ni manque.
  const seen: string[] = [];
  let cursor: string | null = null;
  do {
    const page = await owner.api.shows(org, cursor, 1);
    assert.equal(page.results.length, 1);
    seen.push(...page.results.map((show) => show.id));
    cursor = page.next;
  } while (cursor);
  assert.equal(new Set(seen).size, 3);

  const noel = shows.results.find((show) => show.title.startsWith('Culte de Noël'));
  assert.ok(noel);
  const detail = await owner.api.show(org, noel.id);
  assert.equal(detail.current_revision, 3);
  assert.equal(detail.revision?.number, 3);
  assert.ok(Array.isArray(detail.revision?.manifest.items));

  const history = await owner.api.revisions(org, noel.id);
  assert.deepEqual(history.map((revision) => revision.number), [3, 2, 1]);
  assert.equal(history[2]?.author_email, 'editeur@demo.exemple');
  assert.equal(history[1]?.author_installation_name, 'Régie principale');
  assert.equal(history[0]?.author_installation_name, 'Régie de secours');
  // Une ancienne révision se relit telle qu'elle a été publiée, plus courte que la courante.
  const first = await owner.api.revision(org, noel.id, 1);
  assert.equal((first.manifest.items as unknown[]).length, 4);
  assert.equal((detail.revision?.manifest.items as unknown[]).length, 7);
  await refused(owner.api.revision(org, noel.id, 9), 404, 'not_found');
});

test('membres : inviter, changer de rôle, suspendre, retirer — et toujours garder un propriétaire', { skip }, async () => {
  const owner = await signedIn('proprietaire');
  const membership = membershipOf(owner.me, 'demonstration');
  const org = membership.organization_id;
  assert.deepEqual(assignableRoles(membership), ['owner', 'admin', 'editor', 'operator', 'viewer']);

  const before = await owner.api.members(org);
  assert.equal(before.length, 6);   // cinq comptes et une invitation
  const invited = await owner.api.invite(org, ' Nouvelle.Personne@demo.exemple ', 'operator');
  assert.equal(invited.status, 'invited');
  assert.equal(invited.email, 'nouvelle.personne@demo.exemple');
  await refused(owner.api.invite(org, 'nouvelle.personne@demo.exemple', 'viewer'), 409, 'already_member');
  await refused(owner.api.invite(org, 'pas-une-adresse', 'viewer'), 400, 'validation_error');

  const reader = before.find((member) => member.email === 'lecteur@demo.exemple');
  assert.ok(reader);
  assert.equal((await signedIn('lecteur')).me.organizations.length, 1);
  assert.equal((await owner.api.updateMember(org, reader.id, { role: 'operator' })).role, 'operator');
  assert.equal((await owner.api.updateMember(org, reader.id, { status: 'suspended' })).status, 'suspended');
  // Suspendu : sa session, pourtant déjà ouverte, n'a plus aucun accès à l'organisation — aussitôt.
  const suspended = sessions.get('lecteur') ?? (await signedIn('lecteur'));
  assert.equal((await suspended.api.me())?.organizations.length, 0);
  await refused(suspended.api.shows(org), 404, 'not_found');
  assert.equal((await owner.api.updateMember(org, reader.id, { status: 'active', role: 'viewer' })).status, 'active');

  await owner.api.removeMember(org, invited.id);
  assert.equal((await owner.api.members(org)).length, 6);

  // Dernier propriétaire : ni rétrogradé, ni suspendu, ni retiré.
  const self = before.find((member) => member.email === 'proprietaire@demo.exemple');
  assert.ok(self);
  await refused(owner.api.updateMember(org, self.id, { role: 'admin' }), 409, 'last_owner');
  await refused(owner.api.updateMember(org, self.id, { status: 'suspended' }), 409, 'last_owner');
  await refused(owner.api.removeMember(org, self.id), 409, 'last_owner');
  assert.equal((await owner.api.members(org)).find((member) => member.id === self.id)?.role, 'owner');
});

test('réglages : la modification part de la version lue, et une version périmée est refusée', { skip }, async () => {
  const owner = await signedIn('proprietaire');
  const org = membershipOf(owner.me, 'demonstration').organization_id;
  const read = await owner.api.organization(org);
  assert.ok(read.etag.length > 0);
  const updated = await owner.api.updateOrganization(org, read.etag, { timezone: 'Europe/Paris' });
  assert.equal(updated.value.timezone, 'Europe/Paris');
  assert.notEqual(updated.etag, read.etag);
  // Un second écran, resté sur l'ancienne version, ne peut rien écraser.
  const stale = await refused(owner.api.updateOrganization(org, read.etag, { name: 'Écrasement' }), 412, 'precondition_failed');
  assert.equal(stale.extra.current_etag, updated.etag);
  assert.equal((await owner.api.organization(org)).value.name, 'Assemblée de démonstration');
  await refused(owner.api.updateOrganization(org, updated.etag, { timezone: 'Lune/Mer-de-la-Tranquillité' }), 400, 'validation_error');
});

test('médias : un vrai téléversement, vérifié par le serveur ; un contenu qui diffère est rejeté', { skip }, async () => {
  const editor = await signedIn('editeur');
  const membership = membershipOf(editor.me, 'demonstration');
  const org = membership.organization_id;
  assert.ok(can(membership, 'assets.write'));

  const bytes = new TextEncoder().encode('Contenu d\'essai de Lyne Admin — '.repeat(2000)).buffer as ArrayBuffer;
  const stages: string[] = [];
  const asset = await editor.api.uploadAsset(org, { name: 'notes-d-essai.txt', type: 'text/plain', size: bytes.byteLength, arrayBuffer: async () => bytes },
    { source: 'Écrit pour l\'essai', rights_status: 'owned' }, (stage) => stages.push(stage));
  assert.equal(asset.status, 'ready');
  assert.equal(asset.size, bytes.byteLength);
  assert.equal(asset.kind, 'other');
  assert.deepEqual(stages, ['hashing', 'announcing', 'sending', 'verifying']);
  const listed = await editor.api.assets(org);
  assert.ok(listed.results.some((entry) => entry.id === asset.id));
  assert.ok(listed.results.some((entry) => entry.name === 'fond-gris.png'));

  // Empreinte annoncée qui ne correspond pas au contenu envoyé (fichier altéré en route, par exemple) :
  // le serveur supprime le contenu reçu et le dit ; le média n'apparaît pas dans la bibliothèque.
  const tampering = browser({ digest: async () => 'a'.repeat(64) }, editor.jar);   // même session, autre onglet
  await refused(tampering.api.uploadAsset(org, { name: 'altere.txt', type: 'text/plain', size: bytes.byteLength, arrayBuffer: async () => bytes }, {}),
    422, 'checksum_mismatch');
  assert.ok(!(await editor.api.assets(org)).results.some((entry) => entry.name === 'altere.txt'));
});

test('postes : liste, révocation, et le journal en garde la trace', { skip }, async () => {
  const admin = await signedIn('admin');
  const membership = membershipOf(admin.me, 'demonstration');
  const org = membership.organization_id;
  assert.ok(can(membership, 'devices.revoke') && !can(membership, 'owners.manage'));
  // Un administrateur ne peut ni nommer ni gérer un propriétaire.
  assert.ok(!assignableRoles(membership).includes('owner'));
  assert.equal(canManageMember(membership, 'owner'), false);
  await refused(admin.api.invite(org, 'futur.proprietaire@demo.exemple', 'owner'), 403, 'permission_denied');

  const stations = await admin.api.installations(org);
  assert.equal(stations.length, 3);
  assert.equal(stations.filter((station) => station.revoked).length, 1);
  const backup = stations.find((station) => station.name === 'Régie de secours');
  assert.ok(backup && !backup.revoked && backup.key_fingerprint.length === 64);
  await admin.api.revokeInstallation(org, backup.id);
  const after = await admin.api.installations(org);
  assert.equal(after.find((station) => station.id === backup.id)?.revoked, true);
  await refused(admin.api.revokeInstallation(org, '00000000-0000-4000-8000-000000000000'), 404, 'not_found');

  const journal = await admin.api.audit(org, null, 5);
  assert.equal(journal.events.length, 5);
  assert.equal(journal.events[0]?.action, 'installation.revoked');
  assert.equal(journal.events[0]?.actor, 'user:admin@demo.exemple');
  assert.ok(journal.next_cursor !== null);
  const older = await admin.api.audit(org, journal.next_cursor, 200);
  assert.ok(older.events.length > 0);
  assert.ok(older.events.every((event) => event.id < (journal.events.at(-1)?.id ?? 0)));
  // Rien de secret dans le journal.
  const everything = JSON.stringify([...journal.events, ...older.events]);
  assert.ok(!everything.includes(PASSWORD));
  assert.ok(!/password|csrf|sessionid|signature/i.test(everything));
});

test('le serveur fait respecter les rôles, quoi que montre l\'interface', { skip }, async () => {
  const viewer = await signedIn('lecteur');
  const membership = membershipOf(viewer.me, 'demonstration');
  const org = membership.organization_id;
  assert.deepEqual([...membership.permissions].sort(), ['assets.read', 'org.settings.read', 'shows.read']);
  // Ce que l'interface lui montre…
  assert.equal((await viewer.api.shows(org)).results.length, 3);
  assert.equal((await viewer.api.organization(org)).value.slug, 'demonstration');
  // … et ce que le serveur lui refuse même s'il appelle l'API à la main.
  const denied = await refused(viewer.api.members(org), 403, 'permission_denied');
  assert.equal(denied.extra.required_permission, 'members.read');
  await refused(viewer.api.installations(org), 403, 'permission_denied');
  await refused(viewer.api.audit(org), 403, 'permission_denied');
  await refused(viewer.api.invite(org, 'x@demo.exemple', 'viewer'), 403, 'permission_denied');
  const etag = (await viewer.api.organization(org)).etag;
  await refused(viewer.api.updateOrganization(org, etag, { name: 'Renommée par un lecteur' }), 403, 'permission_denied');
  const bytes = new ArrayBuffer(16);
  await refused(viewer.api.uploadAsset(org, { name: 'x.bin', type: '', size: 16, arrayBuffer: async () => bytes }, {}), 403, 'permission_denied');
  assert.equal(viewer.lost(), 0);   // un refus de permission n'est pas une session perdue

  const operator = await signedIn('operateur');
  const operatorMembership = membershipOf(operator.me, 'demonstration');
  assert.ok(can(operatorMembership, 'devices.read') && !can(operatorMembership, 'devices.revoke'));
  const stations = await operator.api.installations(org);
  const main = stations.find((station) => station.name === 'Régie principale');
  assert.ok(main);
  await refused(operator.api.revokeInstallation(org, main.id), 403, 'permission_denied');

  const editor = await signedIn('editeur');
  assert.ok((await editor.api.members(org)).length >= 6);          // il voit les membres…
  await refused(editor.api.invite(org, 'x@demo.exemple', 'viewer'), 403, 'permission_denied');   // … sans pouvoir en inviter
});

test('une autre organisation reste invisible, même en connaissant ses identifiants', { skip }, async () => {
  const owner = await signedIn('proprietaire');
  const org = membershipOf(owner.me, 'demonstration').organization_id;
  const show = (await owner.api.shows(org)).results[0];
  const station = (await owner.api.installations(org))[0];
  assert.ok(show && station);

  const stranger = await signedIn('ailleurs');
  assert.deepEqual(stranger.me.organizations.map((entry) => entry.slug), ['autre-demonstration']);
  await refused(stranger.api.shows(org), 404, 'not_found');
  await refused(stranger.api.show(org, show.id), 404, 'not_found');
  await refused(stranger.api.revisions(org, show.id), 404, 'not_found');
  await refused(stranger.api.members(org), 404, 'not_found');
  await refused(stranger.api.revokeInstallation(org, station.id), 404, 'not_found');
  // Depuis sa propre organisation, viser le service d'une autre ne donne rien non plus.
  const own = membershipOf(stranger.me, 'autre-demonstration').organization_id;
  await refused(stranger.api.show(own, show.id), 404, 'not_found');
  assert.equal((await owner.api.installations(org)).find((entry) => entry.id === station.id)?.revoked, station.revoked);
});

test('une invitation s\'accepte, et la déconnexion ferme vraiment la session', { skip }, async () => {
  const owner = await signedIn('proprietaire');
  const invitation = owner.me.invitations[0];
  assert.ok(invitation);
  await owner.api.acceptInvitation(invitation.id);
  const me = await owner.api.me();
  assert.deepEqual(me?.organizations.map((entry) => entry.slug).sort(), ['autre-demonstration', 'demonstration']);
  assert.equal(me?.invitations.length, 0);
  assert.equal(membershipOf(me ?? { organizations: [] }, 'autre-demonstration').role satisfies Role, 'viewer');

  const org = membershipOf(owner.me, 'demonstration').organization_id;
  await owner.api.logout();
  assert.equal(await owner.api.me(), null);
  assert.ok(!owner.cookieNames().includes('sessionid'));
  // Après la déconnexion, une action signale la perte de session au lieu d'échouer en silence.
  await refused(owner.api.members(org), 401, 'not_authenticated');
  assert.equal(owner.lost(), 1);
});

test('trop d\'essais de connexion sont ralentis par le serveur, et le client le dit', { skip }, async () => {
  // À lancer en dernier : cet essai épuise volontairement la limite de dix connexions par minute.
  const impatient = browser();
  let slowed: ApiError | null = null;
  for (let attempt = 0; attempt < 14 && !slowed; attempt += 1) {
    try {
      await impatient.api.login('proprietaire@demo.exemple', 'mauvais-mot-de-passe');
    } catch (error) {
      assert.ok(error instanceof ApiError);
      if (error.status === 429) slowed = error;
      else assert.equal(error.code, 'invalid_credentials');
    }
  }
  assert.ok(slowed, 'le serveur aurait dû ralentir les essais');
  assert.equal(slowed.code, 'rate_limited');
  assert.equal(slowed.transient, true);
  assert.ok(slowed.detail.length > 0);
  // Même le bon mot de passe attend : la limite ne se contourne pas.
  await refused(impatient.api.login('proprietaire@demo.exemple', PASSWORD), 429, 'rate_limited');
});
