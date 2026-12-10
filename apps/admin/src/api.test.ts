// Client de l'API Lyne Admin, essayé contre un faux serveur qui garde chaque
// requête : jeton anti-CSRF, erreurs décrites par le serveur, concurrence,
// pagination, téléversement. Le parcours contre la vraie API est dans e2e/.

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { AdminApi, ApiError, cursorOf, fieldErrors, kindOfMime, normalizedMime, sha256Hex } from './api.ts';

interface Seen {
  method: string;
  url: string;
  headers: Record<string, string>;
  body: string | ArrayBuffer | null;
  credentials: string | undefined;
}

type Handler = (request: Seen) => Response | Promise<Response>;

function json(status: number, body: unknown, headers: Record<string, string> = {}): Response {
  return new Response(status === 204 ? null : JSON.stringify(body), { status, headers: { 'Content-Type': 'application/json', ...headers } });
}

function problem(status: number, code: string, detail: string, extra: Record<string, unknown> = {}): Response {
  return new Response(JSON.stringify({ type: 'about:blank', title: 'Refus', status, code, detail, instance: '/x', ...extra }),
    { status, headers: { 'Content-Type': 'application/problem+json' } });
}

// Faux serveur : répond au jeton anti-CSRF, délègue le reste à `handler`.
function server(handler: Handler, options: { tokens?: string[] } = {}) {
  const seen: Seen[] = [];
  const tokens = options.tokens ?? ['jeton-1', 'jeton-2', 'jeton-3'];
  let issued = 0;
  let lost = 0;
  const send = async (url: string, init: RequestInit): Promise<Response> => {
    const headers: Record<string, string> = {};
    for (const [name, value] of Object.entries((init.headers ?? {}) as Record<string, string>)) headers[name.toLowerCase()] = value;
    const request: Seen = {
      method: init.method ?? 'GET', url, headers,
      body: (init.body ?? null) as string | ArrayBuffer | null, credentials: init.credentials,
    };
    seen.push(request);
    if (url.endsWith('/api/v1/auth/csrf')) return json(200, { csrf_token: tokens[Math.min(issued++, tokens.length - 1)] });
    return handler(request);
  };
  const api = new AdminApi(send, { onSessionLost: () => { lost += 1; }, randomId: () => 'identifiant-fixe' });
  return { api, seen, lostCount: () => lost, calls: (part: string) => seen.filter((request) => request.url.includes(part)) };
}

test('la session se lit sans jeton, et son absence n\'est pas une erreur', async () => {
  const anonymous = server(() => problem(401, 'not_authenticated', 'Connexion requise.'));
  assert.equal(await anonymous.api.me(), null);
  assert.equal(anonymous.lostCount(), 0);                       // personne n'était connecté : rien n'a été « perdu »
  assert.equal(anonymous.seen.length, 1);
  assert.equal(anonymous.seen[0]?.headers['x-csrftoken'], undefined);
  assert.equal(anonymous.seen[0]?.credentials, 'include');

  const me = { user: { id: 'u', email: 'a@exemple.org', display_name: '', locale: 'fr' }, organizations: [], invitations: [] };
  const known = server(() => json(200, me));
  assert.deepEqual(await known.api.me(), me);
});

test('la connexion porte le jeton anti-CSRF, et le mot de passe ne voyage que là', async () => {
  const { api, seen, calls } = server((request) => {
    if (request.url.endsWith('/auth/login')) return json(200, { id: 'u', email: 'a@exemple.org', display_name: '', locale: 'fr' });
    return json(200, []);
  });
  await api.login('  a@exemple.org ', 'mot-de-passe-d-essai');
  const login = calls('/auth/login')[0];
  assert.equal(login?.method, 'POST');
  assert.equal(login?.headers['x-csrftoken'], 'jeton-1');
  assert.deepEqual(JSON.parse(login?.body as string), { email: 'a@exemple.org', password: 'mot-de-passe-d-essai' });

  // Le serveur change le jeton à la connexion : l'écriture suivante en redemande un.
  await api.invite('org', 'b@exemple.org', 'viewer');
  assert.equal(calls('/auth/csrf').length, 2);
  assert.equal(calls('/members')[0]?.headers['x-csrftoken'], 'jeton-2');
  for (const request of seen) {
    if (!request.url.endsWith('/auth/login')) assert.ok(!String(request.body ?? '').includes('mot-de-passe-d-essai'));
    for (const value of Object.values(request.headers)) assert.ok(!value.includes('mot-de-passe-d-essai'));
  }
});

test('un jeton périmé est renouvelé une fois, pas davantage', async () => {
  let refusals = 1;
  const once = server((request) => {
    if (request.method === 'POST' && refusals-- > 0) return problem(403, 'csrf_failed', 'Jeton anti-CSRF absent ou invalide.');
    return json(201, { id: 'm', email: 'b@exemple.org', display_name: '', role: 'viewer', status: 'invited', invited_at: null, joined_at: null });
  });
  const member = await once.api.invite('org', 'b@exemple.org', 'viewer');
  assert.equal(member.status, 'invited');
  assert.deepEqual(once.calls('/members').map((request) => request.headers['x-csrftoken']), ['jeton-1', 'jeton-2']);

  const always = server(() => problem(403, 'csrf_failed', 'Jeton anti-CSRF absent ou invalide.'));
  await assert.rejects(always.api.invite('org', 'b@exemple.org', 'viewer'), (error: ApiError) => error.code === 'csrf_failed');
  assert.equal(always.calls('/members').length, 2);

  // Un autre refus 403 n'est jamais rejoué.
  const denied = server(() => problem(403, 'permission_denied', 'Votre rôle ne le permet pas.', { required_permission: 'members.invite' }));
  await assert.rejects(denied.api.invite('org', 'b@exemple.org', 'viewer'), (error: ApiError) => {
    assert.equal(error.code, 'permission_denied');
    assert.equal(error.extra.required_permission, 'members.invite');
    return true;
  });
  assert.equal(denied.calls('/members').length, 1);
});

test('les refus du serveur gardent leur code, leur message et leurs détails', async () => {
  const invalid = server(() => problem(400, 'validation_error', 'Certains champs sont manquants ou invalides.',
    { errors: { email: ['Saisissez une adresse e-mail valide.'], non_field_errors: ['Indiquez un rôle ou un état.'] } }));
  try {
    await invalid.api.invite('org', 'pas-une-adresse', 'viewer');
    assert.fail('le refus aurait dû être levé');
  } catch (error) {
    assert.ok(error instanceof ApiError);
    assert.equal(error.status, 400);
    assert.equal(error.code, 'validation_error');
    assert.equal(error.detail, 'Certains champs sont manquants ou invalides.');
    assert.equal(error.transient, false);
    assert.deepEqual(fieldErrors(error), ['email : Saisissez une adresse e-mail valide.', 'Indiquez un rôle ou un état.']);
  }
  assert.deepEqual(fieldErrors(new Error('autre')), []);

  // Réponse sans corps exploitable : décrite par son statut, jamais prise pour un succès.
  const broken = server(() => new Response('<html>erreur</html>', { status: 502 }));
  await assert.rejects(broken.api.members('org'), (error: ApiError) => error.code === 'server_error' && error.transient);
  const garbled = server(() => new Response('pas du JSON', { status: 200 }));
  await assert.rejects(garbled.api.members('org'), (error: ApiError) => error.code === 'bad_response');
});

test('une session perdue est signalée, un serveur injoignable aussi', async () => {
  const expired = server(() => problem(401, 'not_authenticated', 'Connexion requise.'));
  await assert.rejects(expired.api.members('org'), (error: ApiError) => error.status === 401);
  assert.equal(expired.lostCount(), 1);

  // Mauvais mot de passe : un refus de connexion n'est pas une session perdue.
  const wrong = server(() => problem(401, 'invalid_credentials', 'Adresse e-mail ou mot de passe incorrect.'));
  await assert.rejects(wrong.api.login('a@exemple.org', 'x'), (error: ApiError) => error.code === 'invalid_credentials');
  assert.equal(wrong.lostCount(), 0);

  const offline = new AdminApi(async () => { throw new TypeError('fetch failed'); });
  await assert.rejects(offline.members('org'), (error: ApiError) => error.code === 'network' && error.transient && error.status === 0);
});

test('une organisation se modifie avec l\'étiquette de la version lue', async () => {
  const organization = { id: 'org', name: 'Assemblée', slug: 'assemblee', timezone: 'Europe/Paris', language: 'fr', settings: {}, status: 'active', created_at: '', updated_at: '' };
  const { api, calls } = server((request) => {
    if (request.method === 'GET') return json(200, organization, { ETag: '"v3"' });
    if (request.headers['if-match'] !== '"v3"') return problem(412, 'precondition_failed', 'Elle a été modifiée depuis votre lecture.', { current_etag: '"v4"' });
    return json(200, { ...organization, name: 'Assemblée renommée' }, { ETag: '"v4"' });
  });
  const read = await api.organization('org');
  assert.equal(read.etag, '"v3"');
  const updated = await api.updateOrganization('org', read.etag, { name: 'Assemblée renommée' });
  assert.equal(updated.value.name, 'Assemblée renommée');
  assert.equal(updated.etag, '"v4"');
  const patch = calls('/organizations/org').find((request) => request.method === 'PATCH');
  assert.equal(patch?.headers['if-match'], '"v3"');
  assert.deepEqual(JSON.parse(patch?.body as string), { name: 'Assemblée renommée' });

  // Étiquette périmée : refus explicite, rien n'est écrasé en silence.
  await assert.rejects(api.updateOrganization('org', '"v2"', { name: 'x' }), (error: ApiError) => {
    assert.equal(error.status, 412);
    assert.equal(error.code, 'precondition_failed');
    assert.equal(error.extra.current_etag, '"v4"');
    return true;
  });
});

test('les listes se parcourent par curseur, quel que soit le nom sous lequel le serveur se voit', async () => {
  const { api, calls } = server((request) => {
    const url = new URL(request.url, 'http://ici');
    if (!url.searchParams.get('cursor')) {
      return json(200, { next: 'http://serveur-interne:8010/api/v1/organizations/org/shows?cursor=cD0yMDI2&limit=2', previous: null, results: [{ id: 'a' }, { id: 'b' }] });
    }
    return json(200, { next: null, previous: 'x', results: [{ id: 'c' }] });
  });
  const first = await api.shows('org', null, 2);
  assert.deepEqual(first.results.map((show) => show.id), ['a', 'b']);
  assert.equal(first.next, 'cD0yMDI2');
  const second = await api.shows('org', first.next, 2);
  assert.deepEqual(second.results.map((show) => show.id), ['c']);
  assert.equal(second.next, null);
  // La page suivante est demandée à NOTRE adresse, avec le seul curseur : jamais à l'adresse interne du serveur.
  assert.ok(calls('/shows')[1]?.url.startsWith('/api/v1/organizations/org/shows?'));
  assert.ok(calls('/shows')[1]?.url.includes('cursor=cD0yMDI2'));

  assert.equal(cursorOf(null), null);
  assert.equal(cursorOf('/api/v1/x?cursor=abc'), 'abc');
  assert.equal(cursorOf('http://h/api/v1/x?limit=2'), null);
});

test('un média est annoncé, envoyé à l\'adresse signée, puis vérifié', async () => {
  const bytes = new TextEncoder().encode('contenu du fichier').buffer as ArrayBuffer;
  const expected = await sha256Hex(bytes);
  assert.equal(await sha256Hex(new ArrayBuffer(0)), 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855');
  const asset = { id: 'media-1', kind: 'image', name: 'mire.png', mime: 'image/png', size: bytes.byteLength, sha256: expected, provenance: {}, status: 'pending', revision: 1, created_at: '', updated_at: '' };

  const { api, seen } = server((request) => {
    if (request.url.endsWith('/assets/uploads')) return json(201, { asset, upload_url: 'http://ici/api/v1/uploads/intention-1?signature=sig', upload_method: 'PUT', expires_at: '' });
    if (request.url.includes('/uploads/intention-1')) return json(200, { received_bytes: bytes.byteLength });
    if (request.url.endsWith('/complete')) return json(200, { ...asset, status: 'ready' });
    return problem(404, 'not_found', 'Introuvable.');
  });
  const stages: string[] = [];
  const done = await api.uploadAsset('org', { name: 'mire.png', type: 'Image/PNG; charset=binary', size: bytes.byteLength, arrayBuffer: async () => bytes },
    { source: 'Équipe Lyne', rights_status: 'owned' }, (stage) => stages.push(stage));
  assert.equal(done.status, 'ready');
  assert.deepEqual(stages, ['hashing', 'announcing', 'sending', 'verifying']);

  const [announce, put, complete] = seen.filter((request) => !request.url.endsWith('/auth/csrf'));
  assert.deepEqual(JSON.parse(announce?.body as string), {
    name: 'mire.png', kind: 'image', mime: 'image/png', size: bytes.byteLength, sha256: expected,
    provenance: { source: 'Équipe Lyne', rights_status: 'owned' },
  });
  // L'envoi du contenu : à l'adresse signée, sans cookie ni jeton, avec le type annoncé et les octets tels quels.
  assert.equal(put?.method, 'PUT');
  assert.equal(put?.url, 'http://ici/api/v1/uploads/intention-1?signature=sig');
  assert.equal(put?.credentials, 'omit');
  assert.equal(put?.headers['content-type'], 'image/png');
  assert.equal(put?.headers['x-csrftoken'], undefined);
  assert.equal(put?.body, bytes);
  // La vérification porte une clé d'idempotence : rejouée, elle ne refait pas le travail.
  assert.equal(complete?.headers['idempotency-key'], 'identifiant-fixe');
  assert.ok(complete?.url.endsWith('/organizations/org/assets/media-1/complete'));
});

test('un téléversement refusé dit pourquoi et ne se déclare pas réussi', async () => {
  const bytes = new ArrayBuffer(8);
  const asset = { id: 'media-1', kind: 'other', name: 'x.bin', mime: 'application/octet-stream', size: 8, sha256: '', provenance: {}, status: 'pending', revision: 1, created_at: '', updated_at: '' };
  const source = { name: 'x.bin', type: '', size: 8, arrayBuffer: async () => bytes };

  const tooBig = server(() => problem(413, 'asset_too_large', 'La taille maximale est de 10 octets.'));
  await assert.rejects(tooBig.api.uploadAsset('org', source, {}), (error: ApiError) => error.code === 'asset_too_large');
  assert.equal(tooBig.calls('/uploads/').length, 0);            // rien n'est envoyé après un refus de l'annonce

  const mismatch = server((request) => {
    if (request.url.endsWith('/assets/uploads')) return json(201, { asset, upload_url: '/api/v1/uploads/i?signature=s', upload_method: 'PUT', expires_at: '' });
    if (request.url.includes('/uploads/i')) return json(200, { received_bytes: 8 });
    return problem(422, 'checksum_mismatch', 'La taille ou l\'empreinte du contenu reçu ne correspond pas : il a été supprimé.');
  });
  await assert.rejects(mismatch.api.uploadAsset('org', source, {}), (error: ApiError) => error.code === 'checksum_mismatch');

  const expired = server((request) => {
    if (request.url.endsWith('/assets/uploads')) return json(201, { asset, upload_url: '/api/v1/uploads/i?signature=s', upload_method: 'PUT', expires_at: '' });
    return problem(403, 'upload_url_invalid', 'Cette adresse est expirée ou n\'a pas été émise par ce serveur.');
  });
  await assert.rejects(expired.api.uploadAsset('org', source, {}), (error: ApiError) => error.code === 'upload_url_invalid');
  assert.equal(expired.calls('/complete').length, 0);
  // Fichier sans type déclaré : annoncé sous le type neutre, que le serveur accepte.
  assert.equal(JSON.parse(expired.calls('/assets/uploads')[0]?.body as string).mime, 'application/octet-stream');
});

test('retraits et révocations : une réponse vide est un succès, un refus reste un refus', async () => {
  const { api, calls } = server((request) => (request.url.includes('/installations/absent') ? problem(404, 'not_found', 'Ce poste n\'existe pas dans cette organisation.') : json(204, null)));
  await api.revokeInstallation('org', 'poste-1');
  await api.removeMember('org', 'membre-1');
  assert.equal(calls('/installations/poste-1')[0]?.method, 'DELETE');
  assert.equal(calls('/installations/poste-1')[0]?.headers['x-csrftoken'], 'jeton-1');
  await assert.rejects(api.revokeInstallation('org', 'absent'), (error: ApiError) => error.status === 404);
});

test('le journal se lit par curseur numérique', async () => {
  const { api, calls } = server(() => json(200, { events: [{ id: 41, action: 'member.invited' }], next_cursor: 41 }));
  const page = await api.audit('org');
  assert.equal(page.next_cursor, 41);
  await api.audit('org', 41, 20);
  assert.ok(calls('/audit')[0]?.url.endsWith('/audit?limit=50'));
  assert.ok(calls('/audit')[1]?.url.endsWith('/audit?limit=20&cursor=41'));
});

test('types de fichiers : famille reconnue, forme acceptée par le serveur', () => {
  assert.equal(kindOfMime('image/png'), 'image');
  assert.equal(kindOfMime('video/mp4'), 'video');
  assert.equal(kindOfMime('audio/mpeg'), 'audio');
  assert.equal(kindOfMime('application/pdf'), 'other');
  assert.equal(normalizedMime('Video/MP4'), 'video/mp4');
  assert.equal(normalizedMime('text/plain; charset=utf-8'), 'text/plain');
  assert.equal(normalizedMime(''), 'application/octet-stream');
  assert.equal(normalizedMime('n\'importe quoi'), 'application/octet-stream');
});
