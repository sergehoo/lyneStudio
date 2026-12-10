// Essais du client du protocole 2, sans navigateur : transport et horloge
// factices, vraies clés WebCrypto. Les signatures envoyées sont vérifiées
// contre les messages décrits dans la documentation du protocole.
// Lancement : pnpm test (Node ≥ 23.6, qui exécute le TypeScript directement).

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { RemoteConnection, type Clock, type Transport, type TransportHandlers } from './connection.ts';
import { MemoryIdentityStore, fromBase64Url, toBase64Url, verifySignature, type StoredIdentity } from './identity.ts';
import { allows, authProofMessage, pairProofMessage, parseServerMessage, requiredScope } from './protocol.ts';

// Ce que le stockage garde pour l'appareil (lu par une fonction, pour que le
// compilateur ne fige pas le type après une assertion).
function kept(store: MemoryIdentityStore): StoredIdentity | null {
  return store.stored;
}

// --- Doublures ----------------------------------------------------------------------

class FakeSocket implements Transport {
  private readonly handlers: TransportHandlers;
  sent: Array<Record<string, unknown>> = [];
  closed = false;

  constructor(handlers: TransportHandlers) {
    this.handlers = handlers;
  }

  send(data: string): void {
    if (this.closed) throw new Error('socket fermée');
    this.sent.push(JSON.parse(data) as Record<string, unknown>);
  }

  close(): void {
    this.closed = true;
  }

  // Le poste envoie un message (objet JSON, ou données brutes telles quelles).
  receive(message: unknown): void {
    this.handlers.onMessage(typeof message === 'string' || message instanceof Uint8Array ? message : JSON.stringify(message));
  }

  // Le poste (ou le réseau) coupe la liaison.
  drop(): void {
    this.closed = true;
    this.handlers.onClose();
  }

  lastSent(): Record<string, unknown> {
    const message = this.sent.at(-1);
    assert.ok(message, 'aucun message envoyé');
    return message;
  }

  sentOfType(type: string): Array<Record<string, unknown>> {
    return this.sent.filter((message) => message.type === type);
  }
}

class FakeClock implements Clock {
  private time = Date.UTC(2026, 11, 10, 10, 0, 0);
  private nextHandle = 1;
  private timers = new Map<number, { at: number; callback: () => void }>();

  now(): number {
    return this.time;
  }

  setTimeout(callback: () => void, delayMs: number): unknown {
    const handle = this.nextHandle++;
    this.timers.set(handle, { at: this.time + delayMs, callback });
    return handle;
  }

  clearTimeout(handle: unknown): void {
    this.timers.delete(handle as number);
  }

  advance(ms: number): void {
    const target = this.time + ms;
    for (;;) {
      let next: [number, { at: number; callback: () => void }] | null = null;
      for (const entry of this.timers) {
        if (entry[1].at <= target && (next === null || entry[1].at < next[1].at)) next = entry;
      }
      if (next === null) break;
      this.timers.delete(next[0]);
      this.time = next[1].at;
      next[1].callback();
    }
    this.time = target;
  }
}

// Laisse aboutir les opérations asynchrones en cours (signatures, stockage).
async function settle(): Promise<void> {
  for (let i = 0; i < 6; i += 1) await new Promise<void>((resolve) => setImmediate(resolve));
}

function hello(n = 1) {
  return {
    type: 'hello',
    protocol: 'lyne-control',
    protocol_version: 2,
    installation_id: 'installation-A',
    station: 'Régie',
    connection_id: `connexion-${n}`,
    nonce: toBase64Url(new Uint8Array(32).fill(n)),
    secure: false,
  };
}

function stateMessage(type: 'state.snapshot' | 'state.changed', revision: number, changes: Record<string, unknown> = {}) {
  return {
    type,
    state_revision: revision,
    state: {
      service_open: true,
      service_name: 'Culte',
      service_status: 'live',
      on_air: true,
      rehearsal: false,
      item_index: 0,
      slide_index: 0,
      item_title: 'Chant',
      slide_label: 'Couplet 1',
      slide_text: 'Texte',
      next_label: 'Refrain',
      has_next: true,
      has_previous: false,
      black: false,
      safety: false,
      text_cleared: false,
      media_cleared: false,
      rundown: [{ title: 'Chant', kind: 'song', slide_count: 3, hidden: false }],
      media: { loaded: false, state: 'stopped', name: '' },
      ...changes,
    },
  };
}

const OPERATOR_SCOPES = [
  'state.read', 'show.read', 'outputs.read', 'show.navigate', 'show.jump', 'output.black', 'output.safety', 'output.clear', 'media.control',
];
const DETAILS = { name: 'Téléphone de Marc', platform: 'iPhone' };

function setup(identity = new MemoryIdentityStore()) {
  const clock = new FakeClock();
  const sockets: FakeSocket[] = [];
  let nextId = 1;
  const connection = new RemoteConnection({
    url: 'wss://regie.exemple.test:48620',
    createTransport: (_url, handlers) => {
      const socket = new FakeSocket(handlers);
      sockets.push(socket);
      return socket;
    },
    identity,
    clock,
    newId: () => `commande-${nextId++}`,
  });
  const current = (): FakeSocket => {
    const socket = sockets.at(-1);
    assert.ok(socket, 'aucune socket ouverte');
    return socket;
  };
  return { clock, identity, sockets, connection, current };
}

// Amène la liaison jusqu'à l'état « autorisé » par un jumelage complet.
async function ready(scopes: string[] = OPERATOR_SCOPES, role = 'operator') {
  const context = setup();
  context.connection.start();
  context.current().receive(hello());
  await settle();
  await context.connection.pairWithSecret('jumelage-1', 'secret-1', DETAILS);
  context.current().receive({ type: 'pair.pending', pairing_id: 'jumelage-1' });
  context.current().receive({ type: 'pair.approved', device_id: 'appareil-1', session_id: 's1', role, scopes });
  context.current().receive(stateMessage('state.snapshot', 7));
  await settle();
  assert.equal(context.connection.getSnapshot().phase, 'ready');
  return context;
}

// --- Jumelage -------------------------------------------------------------------------

test('jumelage par QR code : clé créée sur l’appareil, preuve de possession, attente de l’approbation', async () => {
  const { connection, current, identity } = setup();
  connection.start();
  assert.equal(connection.getSnapshot().phase, 'connecting');

  current().receive(hello());
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().station, 'Régie');
  assert.equal(current().sent.length, 0, 'rien n’est envoyé avant le jumelage');
  assert.equal(kept(identity), null, 'pas de clé tant qu’on ne jumelle pas');

  assert.equal(await connection.pairWithSecret('jumelage-1', 'secret-1', DETAILS), true);
  const request = current().lastSent();
  assert.equal(request.type, 'pair.request');
  assert.equal(request.pairing_id, 'jumelage-1');
  assert.equal(request.secret, 'secret-1');
  assert.equal(request.name, 'Téléphone de Marc');
  assert.equal(request.platform, 'iPhone');
  assert.equal(connection.getSnapshot().phase, 'pairing');

  // La clé publique est un point P-256 non compressé, et la signature prouve la possession de la clé privée.
  const publicKey = request.public_key as string;
  assert.equal(fromBase64Url(publicKey).length, 65);
  assert.equal(fromBase64Url(publicKey)[0], 0x04);
  assert.equal(fromBase64Url(request.signature as string).length, 64);
  const proof = pairProofMessage('installation-A', 'connexion-1', hello().nonce, publicKey);
  assert.equal(await verifySignature(publicKey, proof, request.signature as string), true);
  assert.equal(await verifySignature(publicKey, proof + 'x', request.signature as string), false);

  // La clé privée n'est pas exportable : la page elle-même ne peut pas la lire.
  const created = kept(identity);
  assert.ok(created);
  assert.equal(created.keyPair.privateKey.extractable, false);
  await assert.rejects(crypto.subtle.exportKey('pkcs8', created.keyPair.privateKey));
  assert.equal(JSON.stringify(current().sent).includes('"d"'), false);

  current().receive({ type: 'pair.pending', pairing_id: 'jumelage-1' });
  assert.equal(connection.getSnapshot().phase, 'awaiting-approval');
  assert.equal(kept(identity)?.deviceId, null, 'pas d’identifiant avant l’approbation');

  current().receive({ type: 'pair.approved', device_id: 'appareil-1', session_id: 's1', role: 'assistant', scopes: ['state.read', 'show.navigate'] });
  current().receive(stateMessage('state.snapshot', 3));
  await settle();
  const snapshot = connection.getSnapshot();
  assert.equal(snapshot.phase, 'ready');
  assert.equal(snapshot.role, 'assistant');
  assert.deepEqual(snapshot.scopes, ['state.read', 'show.navigate']);
  assert.equal(snapshot.state?.slideLabel, 'Couplet 1');
  assert.equal(snapshot.revision, 3);
  assert.equal(kept(identity)?.deviceId, 'appareil-1');
  assert.equal(kept(identity)?.installationId, 'installation-A');
});

test('jumelage par code de secours', async () => {
  const { connection, current } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  assert.equal(await connection.pairWithCode('123456', DETAILS), true);
  const request = current().lastSent();
  assert.equal(request.code, '123456');
  assert.equal('secret' in request, false);
  assert.equal('pairing_id' in request, false);
  assert.equal(typeof request.signature, 'string');
});

test('secret ou code refusé : retour à l’écran de jumelage avec le motif du poste', async () => {
  const { connection, current } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  await connection.pairWithCode('000000', DETAILS);
  current().receive({ type: 'error', error: { code: 'pairing_failed', message: 'Code ou QR code incorrect ou expiré.' } });
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.deepEqual(connection.getSnapshot().notice, { code: 'pairing_failed', detail: 'Code ou QR code incorrect ou expiré.' });
  connection.dismissNotice();
  assert.equal(connection.getSnapshot().notice, null);
});

test('refus de l’opérateur : liaison coupée puis rouverte sur l’écran de jumelage', async () => {
  const { connection, current, clock, sockets, identity } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  await connection.pairWithSecret('j', 's', DETAILS);
  current().receive({ type: 'pair.pending', pairing_id: 'j' });
  current().receive({ type: 'error', error: { code: 'pairing_refused', message: 'Refusé.' } });
  current().drop();

  assert.equal(connection.getSnapshot().phase, 'offline');
  clock.advance(500);
  assert.equal(sockets.length, 2);
  current().receive(hello(2));
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().notice?.code, 'pairing_refused', 'le motif reste affiché');
  assert.equal(kept(identity)?.deviceId ?? null, null);
});

test('on ne peut jumeler que depuis l’écran de jumelage', async () => {
  const { connection, current } = setup();
  assert.equal(await connection.pairWithCode('123456', DETAILS), false, 'liaison arrêtée');
  connection.start();
  assert.equal(await connection.pairWithCode('123456', DETAILS), false, 'poste pas encore annoncé');
  current().receive(hello());
  await settle();
  const first = connection.pairWithCode('123456', DETAILS);
  assert.equal(await connection.pairWithCode('123456', DETAILS), false, 'demande déjà en cours');
  assert.equal(await first, true);
  assert.equal(current().sentOfType('pair.request').length, 1);
});

test('abandon d’une demande en attente : nouvelle liaison, et une réponse tardive est ignorée', async () => {
  const { connection, current, sockets } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  await connection.pairWithSecret('j', 's', DETAILS);
  current().receive({ type: 'pair.pending', pairing_id: 'j' });
  const first = current();

  connection.cancelPairing();
  assert.equal(first.closed, true);
  assert.equal(sockets.length, 2);
  current().receive(hello(2));
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');

  first.receive({ type: 'pair.approved', device_id: 'vieux', session_id: 's', role: 'operator', scopes: OPERATOR_SCOPES });
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');
});

test('appareil déjà connu du poste : il retient son identifiant et se présente', async () => {
  const { connection, current, identity, sockets } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  await connection.pairWithSecret('j', 's', DETAILS);
  current().receive({ type: 'error', error: { code: 'already_registered', message: 'Déjà jumelé.', device_id: 'appareil-9' } });
  await settle();
  assert.equal(kept(identity)?.deviceId, 'appareil-9');
  assert.equal(sockets.length, 2);
  current().receive(hello(2));
  await settle();
  assert.equal(current().lastSent().type, 'auth');
  assert.equal(current().lastSent().device_id, 'appareil-9');
});

// --- Authentification par signature -------------------------------------------------------

test('reconnexion : défi signé, aucun jeton ni nouveau jumelage', async () => {
  const { connection, current, clock, identity } = await ready();
  current().drop();
  clock.advance(500);
  current().receive(hello(2));
  await settle();

  const auth = current().lastSent();
  assert.deepEqual(Object.keys(auth).sort(), ['device_id', 'signature', 'timestamp', 'type']);
  assert.equal(auth.type, 'auth');
  assert.equal(auth.device_id, 'appareil-1');
  assert.equal(connection.getSnapshot().phase, 'connecting', 'pas autorisé tant que le poste n’a pas vérifié');

  // La signature porte sur ce poste, cet appareil, CETTE connexion et CE défi.
  const paired = kept(identity);
  assert.ok(paired);
  const proof = authProofMessage('installation-A', 'appareil-1', 'connexion-2', hello(2).nonce, auth.timestamp as string);
  assert.equal(await verifySignature(paired.publicKey, proof, auth.signature as string), true);
  const replayed = authProofMessage('installation-A', 'appareil-1', 'connexion-1', hello(1).nonce, auth.timestamp as string);
  assert.equal(await verifySignature(paired.publicKey, replayed, auth.signature as string), false);
  assert.match(auth.timestamp as string, /^\d{4}-\d{2}-\d{2}T\d{2}:\d{2}:\d{2}\.\d{3}Z$/);

  current().receive({ type: 'auth.ok', device_id: 'appareil-1', session_id: 's2', role: 'operator', scopes: OPERATOR_SCOPES });
  current().receive(stateMessage('state.snapshot', 9, { slide_index: 2 }));
  assert.equal(connection.getSnapshot().phase, 'ready');
  assert.equal(connection.getSnapshot().state?.slideIndex, 2);
  assert.equal(connection.getSnapshot().revision, 9);
});

test('appareil inconnu du poste : jumelage et clé oubliés, écran de jumelage', async () => {
  const { connection, current, clock, identity, sockets } = await ready();
  current().drop();
  clock.advance(500);
  current().receive(hello(2));
  await settle();
  current().receive({ type: 'error', error: { code: 'auth_failed', message: 'Appareil inconnu.' } });
  await settle();
  assert.equal(kept(identity), null);
  assert.equal(connection.getSnapshot().role, null);
  assert.equal(connection.getSnapshot().state, null);
  assert.equal(connection.getSnapshot().notice?.code, 'session_ended');
  current().receive(hello(sockets.length));
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(current().sentOfType('auth').length, 0);
});

test('accès retiré par l’opérateur : clé détruite, commandes en cours déclarées échouées', async () => {
  const { connection, current, identity, sockets } = await ready();
  const first = current();
  const pending = connection.send('show.next');
  first.receive({ type: 'revoked' });
  const outcome = await pending;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.status, 'failed');
  assert.equal(outcome.code, 'revoked');
  await settle();

  assert.equal(kept(identity), null);
  assert.equal(first.closed, true);
  assert.equal(connection.getSnapshot().role, null);
  assert.deepEqual(connection.getSnapshot().scopes, []);
  assert.equal(connection.getSnapshot().state, null);
  assert.equal(connection.getSnapshot().notice?.code, 'revoked');
  assert.equal(sockets.length, 2);
  current().receive(hello(2));
  await settle();
  assert.equal(connection.getSnapshot().phase, 'unpaired');
});

test('clé révoquée au jumelage : une clé neuve sera créée au prochain essai', async () => {
  const identity = new MemoryIdentityStore();
  const { connection, current } = setup(identity);
  connection.start();
  current().receive(hello());
  await settle();
  await connection.pairWithSecret('j', 's', DETAILS);
  const firstKey = kept(identity)?.publicKey;
  current().receive({ type: 'error', error: { code: 'key_revoked', message: 'Accès retiré.' } });
  await settle();
  assert.equal(kept(identity), null);
  assert.equal(connection.getSnapshot().notice?.code, 'key_revoked');

  current().receive(hello(2));
  await settle();
  await connection.pairWithSecret('j2', 's2', DETAILS);
  assert.notEqual(kept(identity)?.publicKey, firstKey);
});

test('autre poste à la même adresse : l’ancien jumelage n’est pas présenté', async () => {
  const { connection, current, clock, identity } = await ready();
  current().drop();
  clock.advance(500);
  current().receive({ ...hello(2), installation_id: 'installation-B' });
  await settle();
  assert.equal(current().sentOfType('auth').length, 0, 'aucune signature pour un poste inconnu');
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().notice?.code, 'other_station');
  assert.equal(kept(identity)?.deviceId, 'appareil-1', 'le jumelage du premier poste reste intact');

  // Jumeler ce second poste crée une clé neuve : jamais la même clé pour deux postes.
  const oldKey = kept(identity)?.publicKey;
  await connection.pairWithCode('123456', DETAILS);
  assert.notEqual(kept(identity)?.publicKey, oldKey);
});

test('trop d’essais ou horloge décalée : on n’insiste pas, et on l’explique', async () => {
  const { connection, current, clock, sockets } = await ready();
  current().drop();
  clock.advance(500);
  current().receive(hello(2));
  await settle();
  current().receive({ type: 'error', error: { code: 'rate_limited', message: 'Trop d’essais.' } });
  current().drop();
  assert.equal(connection.getSnapshot().notice?.code, 'rate_limited');
  clock.advance(30_000);
  assert.equal(sockets.length, 2, 'pas de nouvel essai avant une minute');
  clock.advance(30_000);
  assert.equal(sockets.length, 3);

  current().receive(hello(3));
  await settle();
  current().receive({ type: 'error', error: { code: 'clock_skew', message: 'Horloge décalée.' } });
  assert.equal(connection.getSnapshot().notice?.code, 'clock_skew');
});

test('défi expiré : une liaison neuve suffit', async () => {
  const { connection, current, clock, sockets } = await ready();
  current().drop();
  clock.advance(500);
  current().receive(hello(2));
  await settle();
  current().receive({ type: 'error', error: { code: 'nonce_expired', message: 'Défi expiré.' } });
  assert.equal(sockets.length, 3);
  assert.equal(connection.getSnapshot().notice, null);
});

test('« oublier cet appareil » : clé détruite, liaison neuve sans signature', async () => {
  const { connection, current, identity } = await ready();
  connection.forget();
  await settle();
  assert.equal(kept(identity), null);
  current().receive(hello(2));
  await settle();
  assert.equal(current().sentOfType('auth').length, 0);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
});

test('navigateur sans clé d’appareil possible : pas de liaison, jamais de mode dégradé', () => {
  const identity = new MemoryIdentityStore();
  identity.isAvailable = () => false;
  const { connection, sockets } = setup(identity);
  connection.start();
  assert.equal(connection.getSnapshot().phase, 'unsupported');
  assert.equal(connection.getSnapshot().notice?.code, 'unsupported');
  assert.equal(sockets.length, 0);
});

// --- Commandes : identifiées, ordonnées, jamais de faux succès ---------------------------------

test('commande : « accepted » n’est pas un succès, « applied » l’est', async () => {
  const { connection, current } = await ready();
  const promise = connection.send('show.next');
  const sent = current().lastSent();
  assert.equal(sent.type, 'command');
  assert.equal(sent.protocol_version, 2);
  assert.equal(sent.command, 'show.next');
  assert.equal(sent.command_id, 'commande-1');
  assert.equal(sent.idempotency_key, 'commande-1');
  assert.equal(sent.sequence, 1);
  assert.equal(sent.expected_state_revision, 7, 'la commande vaut pour l’état affiché');
  assert.equal(sent.age_ms, 0);
  assert.deepEqual(connection.getSnapshot().pending, ['show.next']);

  let settled = false;
  void promise.then(() => {
    settled = true;
  });
  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'accepted' });
  await settle();
  assert.equal(settled, false, 'mise en file : toujours en attente');
  assert.deepEqual(connection.getSnapshot().pending, ['show.next']);
  assert.equal(connection.getSnapshot().lastOutcome, null);

  current().receive(stateMessage('state.changed', 8, { slide_index: 1, slide_label: 'Refrain' }));
  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'applied', applied_state_revision: 8 });
  const outcome = await promise;
  assert.equal(outcome.ok, true);
  assert.equal(outcome.status, 'applied');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Refrain');
  assert.equal(connection.getSnapshot().revision, 8);
  assert.deepEqual(connection.getSnapshot().pending, []);
});

test('séquence croissante et arguments transmis', async () => {
  const { connection, current } = await ready();
  void connection.send('show.goto', { item: 2, slide: 0 });
  assert.deepEqual(current().lastSent().arguments, { item: 2, slide: 0 });
  assert.equal(current().lastSent().sequence, 1);
  void connection.send('output.black', { on: true });
  assert.deepEqual(current().lastSent().arguments, { on: true });
  assert.equal(current().lastSent().sequence, 2);
  void connection.send('state.get');
  assert.equal('expected_state_revision' in current().lastSent(), false, 'lire l’état ne dépend d’aucune révision');
});

test('refus, échec et expiration : chacun est rapporté tel quel', async () => {
  const { connection, current } = await ready(['state.read', 'show.navigate'], 'assistant');

  const refused = connection.send('output.black');
  current().receive({
    type: 'command.result', command_id: 'commande-1', status: 'rejected', current_state_revision: 7,
    error: { code: 'forbidden', message: 'Cette commande n’est pas permise à cet appareil.' },
  });
  let outcome = await refused;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.status, 'rejected');
  assert.equal(outcome.code, 'forbidden');
  assert.match(outcome.message, /pas permise/);
  assert.equal(connection.getSnapshot().state?.black, false, 'l’état affiché ne change pas');

  const conflict = connection.send('show.next');
  current().receive({
    type: 'command.result', command_id: 'commande-2', status: 'rejected', current_state_revision: 9,
    error: { code: 'state_conflict', message: 'L’état du direct a changé sur le poste.' },
  });
  outcome = await conflict;
  assert.equal(outcome.code, 'state_conflict');

  const failed = connection.send('show.next');
  current().receive({ type: 'command.result', command_id: 'commande-3', status: 'failed', error: { code: 'internal_error', message: 'Erreur.' } });
  assert.equal((await failed).status, 'failed');

  const expired = connection.send('show.next');
  current().receive({ type: 'command.result', command_id: 'commande-4', status: 'expired', error: { code: 'expired', message: 'Trop ancienne.' } });
  outcome = await expired;
  assert.equal(outcome.status, 'expired');
  assert.equal(outcome.ok, false);
});

test('sans réponse du poste : sort inconnu annoncé comme tel, et une réponse tardive ne change rien', async () => {
  const { connection, current, clock } = await ready();
  const promise = connection.send('show.next');
  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'accepted' });
  clock.advance(5999);
  assert.deepEqual(connection.getSnapshot().pending, ['show.next']);
  clock.advance(1);
  const outcome = await promise;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.status, 'unconfirmed');
  assert.equal(outcome.code, 'timeout');
  assert.deepEqual(connection.getSnapshot().pending, []);

  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'applied', applied_state_revision: 8 });
  assert.equal(connection.getSnapshot().lastOutcome?.ok, false, 'le résultat annoncé reste « non confirmé »');
});

test('résultat perdu dans une coupure : même commande renvoyée, même clé, le poste dit ce qu’il en a fait', async () => {
  const { connection, current, clock } = await ready();
  const promise = connection.send('show.next');
  const original = current().lastSent();
  current().drop(); // le résultat n'arrivera jamais par cette liaison
  assert.equal(connection.getSnapshot().phase, 'offline');
  assert.deepEqual(connection.getSnapshot().pending, ['show.next'], 'ni réussie ni échouée : en attente');

  clock.advance(500);
  current().receive(hello(2));
  await settle();
  current().receive({ type: 'auth.ok', device_id: 'appareil-1', session_id: 's2', role: 'operator', scopes: OPERATOR_SCOPES });

  const resent = current().lastSent();
  assert.equal(resent.type, 'command');
  assert.equal(resent.command_id, original.command_id);
  assert.equal(resent.idempotency_key, original.idempotency_key, 'même clé : le poste ne rejouera rien');
  assert.equal(resent.expected_state_revision, original.expected_state_revision);
  assert.equal(resent.sequence, 1, 'nouvelle session, nouvelle séquence');
  assert.equal(resent.age_ms, 500, 'âge mesuré sur l’horloge de l’appareil');

  // Le poste l'avait bien appliquée la première fois : il renvoie le résultat d'origine.
  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'applied', applied_state_revision: 8, duplicate: true });
  const outcome = await promise;
  assert.equal(outcome.ok, true);
});

test('coupure trop longue : la commande en attente finit « non confirmée », jamais réussie', async () => {
  const { connection, current, clock } = await ready();
  const promise = connection.send('output.safety', { on: true });
  current().drop();
  clock.advance(6000);
  const outcome = await promise;
  assert.equal(outcome.status, 'unconfirmed');
  assert.equal(outcome.ok, false);
});

test('hors ligne ou non jumelé : la commande n’est pas envoyée', async () => {
  const { connection, current } = setup();
  connection.start();
  current().receive(hello());
  await settle();
  const outcome = await connection.send('show.next');
  assert.equal(outcome.ok, false);
  assert.equal(outcome.status, 'offline');
  assert.equal(current().sentOfType('command').length, 0);
});

test('les résultats sont rattachés à la bonne commande', async () => {
  const { connection, current } = await ready();
  const first = connection.send('show.next');
  const second = connection.send('output.black');
  assert.deepEqual(connection.getSnapshot().pending, ['show.next', 'output.black']);
  current().receive({ type: 'command.result', command_id: 'commande-2', status: 'rejected', error: { code: 'forbidden', message: 'non' } });
  current().receive({ type: 'command.result', command_id: 'commande-1', status: 'applied', applied_state_revision: 8 });
  assert.equal((await second).ok, false);
  assert.equal((await first).ok, true);
});

// --- État, capacités et reconnexion ------------------------------------------------------------------

test('l’état suit les révisions : un état plus ancien n’écrase jamais un plus récent', async () => {
  const { connection, current } = await ready();
  let notified = 0;
  const unsubscribe = connection.subscribe(() => {
    notified += 1;
  });
  current().receive(stateMessage('state.changed', 9, { black: true }));
  assert.equal(connection.getSnapshot().state?.black, true);
  assert.equal(connection.getSnapshot().revision, 9);
  assert.equal(notified, 1);

  current().receive(stateMessage('state.changed', 8, { black: false }));
  assert.equal(connection.getSnapshot().state?.black, true, 'révision 8 arrivée après la 9 : ignorée');
  assert.equal(notified, 1);
  unsubscribe();
});

test('capacités modifiées sur le poste : la télécommande suit aussitôt', async () => {
  const { connection, current } = await ready(['state.read', 'show.read', 'outputs.read'], 'viewer');
  assert.equal(allows(connection.getSnapshot().scopes, 'show.next'), false);
  current().receive({ type: 'session.updated', role: 'assistant', scopes: ['state.read', 'show.navigate'] });
  assert.equal(connection.getSnapshot().role, 'assistant');
  assert.equal(allows(connection.getSnapshot().scopes, 'show.next'), true);
  assert.equal(allows(connection.getSnapshot().scopes, 'output.black'), false);
});

test('coupure : nouveaux essais espacés ; rôle et dernier état restent lisibles', async () => {
  const { connection, current, clock, sockets } = await ready();
  current().drop();
  assert.equal(connection.getSnapshot().phase, 'offline');
  assert.equal(connection.getSnapshot().role, 'operator');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Couplet 1');
  assert.equal((await connection.send('show.next')).status, 'offline', 'mais aucune commande ne part');

  clock.advance(499);
  assert.equal(sockets.length, 1);
  clock.advance(1);
  assert.equal(sockets.length, 2);
  current().drop();
  clock.advance(1000);
  assert.equal(sockets.length, 3);
  for (let i = 0; i < 6; i += 1) {
    current().drop();
    clock.advance(5000);
  }
  assert.equal(sockets.length, 9, 'l’attente ne dépasse pas 5 s');
});

test('silence prolongé du poste : la liaison est considérée perdue', async () => {
  const { connection, current, clock, sockets } = await ready();
  const first = current();
  clock.advance(10000);
  assert.equal(first.sentOfType('ping').length, 1);
  first.receive({ type: 'pong' });
  clock.advance(20000);
  assert.equal(connection.getSnapshot().phase, 'ready', 'un poste qui répond n’est pas coupé');
  clock.advance(10000);
  assert.equal(first.closed, true);
  assert.notEqual(connection.getSnapshot().phase, 'ready');
  clock.advance(500);
  assert.equal(sockets.length, 2);
});

test('autre version du protocole : arrêt net, aucune signature envoyée', async () => {
  const { connection, current, clock, sockets } = await ready();
  current().drop();
  clock.advance(500);
  current().receive({ ...hello(2), protocol_version: 3 });
  await settle();
  assert.equal(connection.getSnapshot().phase, 'incompatible');
  assert.equal(current().closed, true);
  assert.equal(current().sent.length, 0);
  clock.advance(120_000);
  assert.equal(sockets.length, 2, 'pas de nouvel essai');
});

test('arrêt : plus de liaison ni d’essai programmé', async () => {
  const { connection, current, clock, sockets } = await ready();
  connection.stop();
  assert.equal(connection.getSnapshot().phase, 'stopped');
  assert.equal(current().closed, true);
  clock.advance(120_000);
  assert.equal(sockets.length, 1);
});

// --- Messages du réseau et capacités -----------------------------------------------------------------

test('messages illisibles ou inconnus : ignorés sans casser la liaison', async () => {
  const { connection, current } = await ready();
  for (const raw of ['pas du json', '[]', '42', '{"type":"danse"}', '{"type":"state.changed"}', '{"type":"auth.ok","role":"roi"}',
                     '{"type":"command.result","command_id":"x","status":"peut-être"}']) {
    current().receive(raw);
  }
  current().receive(new Uint8Array([1, 2, 3]));
  assert.equal(connection.getSnapshot().phase, 'ready');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Couplet 1');
});

test('état filtré par les capacités : valeurs neutres pour ce qui n’est pas transmis', () => {
  const message = parseServerMessage('{"type":"state.snapshot","state_revision":4,"state":{"service_open":true,"slide_index":2,"item_index":"x"}}');
  assert.ok(message !== null && message.type === 'state.snapshot');
  assert.equal(message.revision, 4);
  assert.equal(message.state.serviceOpen, true);
  assert.equal(message.state.slideIndex, 2);
  assert.equal(message.state.itemIndex, -1);
  assert.deepEqual(message.state.rundown, []);
  assert.equal(message.state.slideText, '');
  assert.deepEqual(message.state.media, { loaded: false, state: 'stopped', name: '' });
  assert.equal(parseServerMessage('{"type":"state.snapshot","state":{}}'), null, 'sans révision, pas d’état');
});

test('capacités : même tableau que le poste de régie', () => {
  const assistant = ['state.read', 'show.read', 'outputs.read', 'show.navigate', 'output.black', 'output.safety'];
  assert.equal(allows(assistant, 'show.next'), true);
  assert.equal(allows(assistant, 'show.previous'), true);
  assert.equal(allows(assistant, 'output.black'), true);
  assert.equal(allows(assistant, 'show.goto'), false);
  assert.equal(allows(assistant, 'output.clear_text'), false);
  assert.equal(allows(assistant, 'media.play'), false);
  assert.equal(allows(['state.read'], 'show.next'), false);
  assert.equal(allows([], 'state.get'), false);
  assert.equal(requiredScope('output.clear_all'), 'output.clear');
  assert.equal(requiredScope('show.start'), 'show.jump');
});
