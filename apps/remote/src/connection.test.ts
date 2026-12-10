// Essais du client de protocole, sans navigateur : socket et horloge factices.
// Lancement : pnpm test (Node ≥ 23.6, qui exécute le TypeScript directement).

import assert from 'node:assert/strict';
import { test } from 'node:test';

import { RemoteConnection, type Clock, type TokenStore, type Transport, type TransportHandlers } from './connection.ts';
import { parseServerMessage, roleAllows, type LiveState } from './protocol.ts';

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
  private time = 0;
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

class MemoryTokens implements TokenStore {
  value: string | null;
  constructor(initial: string | null = null) {
    this.value = initial;
  }
  load(): string | null {
    return this.value;
  }
  save(token: string): void {
    this.value = token;
  }
  clear(): void {
    this.value = null;
  }
}

const HELLO = { type: 'hello', protocol: 'lyne-control', version: 1, station: 'Régie', pairingRequired: true, approvalRequired: true };

function liveState(changes: Partial<LiveState> = {}): LiveState {
  return {
    serviceOpen: true,
    serviceName: 'Culte',
    serviceStatus: 'live',
    onAir: true,
    rehearsal: false,
    itemIndex: 0,
    slideIndex: 0,
    itemTitle: 'Chant',
    slideLabel: 'Couplet 1',
    slideText: 'Texte',
    nextLabel: 'Refrain',
    hasNext: true,
    hasPrevious: false,
    black: false,
    safety: false,
    textCleared: false,
    mediaCleared: false,
    rundown: [{ title: 'Chant', kind: 'song', slideCount: 3, hidden: false }],
    media: { loaded: false, state: 'stopped', name: '' },
    ...changes,
  };
}

function setup(initialToken: string | null = null) {
  const clock = new FakeClock();
  const tokens = new MemoryTokens(initialToken);
  const sockets: FakeSocket[] = [];
  const connection = new RemoteConnection({
    url: 'ws://poste:48620',
    createTransport: (_url, handlers) => {
      const socket = new FakeSocket(handlers);
      sockets.push(socket);
      return socket;
    },
    tokens,
    clock,
  });
  const current = (): FakeSocket => {
    const socket = sockets.at(-1);
    assert.ok(socket, 'aucune socket ouverte');
    return socket;
  };
  return { clock, tokens, sockets, connection, current };
}

// Amène la liaison jusqu'à l'état « jumelé » avec le rôle voulu.
function ready(role: 'operator' | 'assistant' | 'viewer' = 'operator') {
  const context = setup();
  context.connection.start();
  context.current().receive(HELLO);
  context.connection.pair('123456', 'Téléphone');
  context.current().receive({ type: 'pairing_pending' });
  context.current().receive({ type: 'paired', sessionId: 's1', token: 'jeton-1', role, state: liveState() });
  assert.equal(context.connection.getSnapshot().phase, 'ready');
  return context;
}

// --- Jumelage -------------------------------------------------------------------------

test('jumelage : code, attente de la confirmation du poste, puis session', () => {
  const { connection, current, tokens } = setup();
  assert.equal(connection.getSnapshot().phase, 'stopped');
  connection.start();
  assert.equal(connection.getSnapshot().phase, 'connecting');

  current().receive(HELLO);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().station, 'Régie');
  assert.equal(current().sent.length, 0, 'rien n’est envoyé avant la saisie du code');

  assert.equal(connection.pair('123456', 'Téléphone de Marc'), true);
  assert.deepEqual(current().lastSent(), { type: 'pair', code: '123456', name: 'Téléphone de Marc' });
  assert.equal(connection.getSnapshot().phase, 'pairing');

  current().receive({ type: 'pairing_pending' });
  assert.equal(connection.getSnapshot().phase, 'awaiting-approval');
  assert.equal(tokens.value, null, 'pas de jeton avant la confirmation');

  current().receive({ type: 'paired', sessionId: 's1', token: 'jeton-1', role: 'assistant', state: liveState() });
  const snapshot = connection.getSnapshot();
  assert.equal(snapshot.phase, 'ready');
  assert.equal(snapshot.role, 'assistant');
  assert.equal(snapshot.state?.slideLabel, 'Couplet 1');
  assert.equal(tokens.value, 'jeton-1');
});

test('code refusé : retour à la saisie avec l’explication du poste', () => {
  const { connection, current } = setup();
  connection.start();
  current().receive(HELLO);
  connection.pair('000000', 'Téléphone');
  current().receive({ type: 'error', error: { code: 'pairing_failed', message: 'Code de jumelage incorrect ou expiré.' } });
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.deepEqual(connection.getSnapshot().notice, { code: 'pairing_failed', detail: 'Code de jumelage incorrect ou expiré.' });

  connection.dismissNotice();
  assert.equal(connection.getSnapshot().notice, null);
});

test('refus de l’opérateur : la liaison est coupée puis rouverte sur la saisie du code', () => {
  const { connection, current, clock, sockets, tokens } = setup();
  connection.start();
  current().receive(HELLO);
  connection.pair('123456', 'Inconnu');
  current().receive({ type: 'pairing_pending' });
  current().receive({ type: 'error', error: { code: 'pairing_refused', message: 'Refusé.' } });
  current().drop();

  assert.equal(connection.getSnapshot().phase, 'offline');
  clock.advance(500);
  assert.equal(sockets.length, 2);
  current().receive(HELLO);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().notice?.code, 'pairing_refused', 'le motif reste affiché');
  assert.equal(tokens.value, null);
});

test('on ne peut jumeler que depuis l’écran de saisie', () => {
  const { connection, current } = setup();
  assert.equal(connection.pair('123456', 'x'), false, 'liaison arrêtée');
  connection.start();
  assert.equal(connection.pair('123456', 'x'), false, 'poste pas encore annoncé');
  current().receive(HELLO);
  assert.equal(connection.pair('123456', 'x'), true);
  assert.equal(connection.pair('123456', 'x'), false, 'demande déjà en cours');
  assert.equal(current().sentOfType('pair').length, 1);
});

test('abandon d’une demande en attente : nouvelle liaison, nouvelle saisie', () => {
  const { connection, current, sockets } = setup();
  connection.start();
  current().receive(HELLO);
  connection.pair('123456', 'x');
  current().receive({ type: 'pairing_pending' });
  const first = current();

  connection.cancelPairing();
  assert.equal(first.closed, true);
  assert.equal(sockets.length, 2);
  current().receive(HELLO);
  assert.equal(connection.getSnapshot().phase, 'unpaired');

  // Une réponse tardive de l'ancienne liaison est ignorée.
  first.receive({ type: 'paired', sessionId: 's', token: 'vieux', role: 'operator', state: liveState() });
  assert.equal(connection.getSnapshot().phase, 'unpaired');
});

// --- Reprise par jeton ------------------------------------------------------------------

test('reprise : le jeton enregistré évite un nouveau jumelage', () => {
  const { connection, current } = setup('jeton-connu');
  connection.start();
  current().receive(HELLO);
  assert.deepEqual(current().lastSent(), { type: 'auth', token: 'jeton-connu' });
  assert.equal(connection.getSnapshot().phase, 'connecting');

  current().receive({ type: 'authenticated', sessionId: 's2', role: 'operator', state: liveState({ slideIndex: 2 }) });
  assert.equal(connection.getSnapshot().phase, 'ready');
  assert.equal(connection.getSnapshot().role, 'operator');
  assert.equal(connection.getSnapshot().state?.slideIndex, 2);
});

test('jeton refusé (régie redémarrée) : il est oublié et le code est redemandé', () => {
  const { connection, current, tokens } = setup('jeton-perime');
  connection.start();
  current().receive(HELLO);
  current().receive({ type: 'error', error: { code: 'auth_failed', message: 'Jeton inconnu.' } });
  assert.equal(tokens.value, null);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().notice?.code, 'session_ended');
});

test('régie redémarrée pendant une coupure : rôle et état périmés retirés', () => {
  const { connection, current, clock, tokens } = ready();
  current().drop();
  clock.advance(500);
  current().receive(HELLO);
  assert.deepEqual(current().lastSent(), { type: 'auth', token: 'jeton-1' });
  current().receive({ type: 'error', error: { code: 'auth_failed', message: 'Jeton inconnu.' } });
  const snapshot = connection.getSnapshot();
  assert.equal(snapshot.phase, 'unpaired');
  assert.equal(snapshot.role, null);
  assert.equal(snapshot.state, null);
  assert.equal(tokens.value, null);
});

test('révocation par l’opérateur : jeton oublié, retour à la saisie', () => {
  const { connection, current, tokens, sockets } = ready();
  const first = current();
  first.receive({ type: 'revoked' });
  assert.equal(tokens.value, null);
  assert.equal(first.closed, true);
  assert.equal(connection.getSnapshot().role, null);
  assert.equal(connection.getSnapshot().state, null);
  assert.equal(sockets.length, 2);
  current().receive(HELLO);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
  assert.equal(connection.getSnapshot().notice?.code, 'revoked');
});

test('« oublier cet appareil » : jeton effacé, nouvelle liaison sans authentification', () => {
  const { connection, current, tokens } = ready();
  connection.forget();
  assert.equal(tokens.value, null);
  current().receive(HELLO);
  assert.equal(current().sentOfType('auth').length, 0);
  assert.equal(connection.getSnapshot().phase, 'unpaired');
});

// --- Commandes : jamais de faux succès ---------------------------------------------------------

test('commande confirmée par le poste : succès et état mis à jour', async () => {
  const { connection, current } = ready();
  const promise = connection.send('slide.next');
  const sent = current().lastSent();
  assert.equal(sent.type, 'command');
  assert.equal(sent.name, 'slide.next');
  assert.deepEqual(connection.getSnapshot().pending, ['slide.next']);

  current().receive({ type: 'result', id: sent.id, ok: true, state: liveState({ slideIndex: 1, slideLabel: 'Refrain' }) });
  const outcome = await promise;
  assert.equal(outcome.ok, true);
  assert.equal(outcome.code, '');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Refrain');
  assert.deepEqual(connection.getSnapshot().pending, []);
  assert.equal(connection.getSnapshot().lastOutcome?.ok, true);
});

test('commande avec arguments', () => {
  const { connection, current } = ready();
  void connection.send('slide.goto', { item: 2, slide: 0 });
  assert.deepEqual(current().lastSent().args, { item: 2, slide: 0 });
  void connection.send('output.black', { on: true });
  assert.deepEqual(current().lastSent().args, { on: true });
});

test('commande refusée par le poste : échec avec son motif', async () => {
  const { connection, current } = ready('assistant');
  const promise = connection.send('output.black');
  current().receive({
    type: 'result',
    id: current().lastSent().id,
    ok: false,
    error: { code: 'forbidden', message: 'Cette commande n’est pas permise au rôle de cet appareil.' },
  });
  const outcome = await promise;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.code, 'forbidden');
  assert.match(outcome.message, /pas permise/);
  assert.equal(connection.getSnapshot().state?.black, false, 'l’état affiché ne change pas');
});

test('sans réponse du poste : échec par dépassement de délai, et une réponse tardive ne change rien', async () => {
  const { connection, current, clock } = ready();
  const promise = connection.send('slide.next');
  const id = current().lastSent().id;
  clock.advance(3999);
  assert.deepEqual(connection.getSnapshot().pending, ['slide.next']);
  clock.advance(1);
  const outcome = await promise;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.code, 'timeout');
  assert.deepEqual(connection.getSnapshot().pending, []);

  current().receive({ type: 'result', id, ok: true, state: liveState({ slideIndex: 1 }) });
  assert.equal(connection.getSnapshot().lastOutcome?.ok, false, 'le résultat annoncé reste un échec');
});

test('réponse sans « ok » vrai : traitée comme un échec', async () => {
  const { connection, current } = ready();
  const promise = connection.send('slide.next');
  current().receive({ type: 'result', id: current().lastSent().id, ok: 'oui' });
  assert.equal((await promise).ok, false);
});

test('liaison perdue pendant une commande : échec immédiat, pas d’attente muette', async () => {
  const { connection, current } = ready();
  const promise = connection.send('output.safety', { on: true });
  current().drop();
  const outcome = await promise;
  assert.equal(outcome.ok, false);
  assert.equal(outcome.code, 'connection_lost');
  assert.equal(connection.getSnapshot().phase, 'offline');
});

test('hors ligne ou non jumelé : la commande n’est pas envoyée', async () => {
  const { connection, current } = setup();
  connection.start();
  current().receive(HELLO);
  const outcome = await connection.send('slide.next');
  assert.equal(outcome.ok, false);
  assert.equal(outcome.code, 'offline');
  assert.equal(current().sentOfType('command').length, 0);
});

test('les réponses sont rattachées à la bonne commande', async () => {
  const { connection, current } = ready();
  const first = connection.send('slide.next');
  const firstId = current().lastSent().id;
  const second = connection.send('output.black');
  const secondId = current().lastSent().id;
  assert.notEqual(firstId, secondId);
  assert.deepEqual(connection.getSnapshot().pending, ['slide.next', 'output.black']);

  current().receive({ type: 'result', id: secondId, ok: false, error: { code: 'forbidden', message: 'non' } });
  current().receive({ type: 'result', id: firstId, ok: true, state: liveState({ slideIndex: 1 }) });
  assert.equal((await second).ok, false);
  assert.equal((await first).ok, true);
});

// --- État diffusé et reconnexion -------------------------------------------------------------------

test('un changement fait sur le poste met à jour la télécommande', () => {
  const { connection, current } = ready();
  let notified = 0;
  const unsubscribe = connection.subscribe(() => {
    notified += 1;
  });
  current().receive({ type: 'state', state: liveState({ black: true }) });
  assert.equal(connection.getSnapshot().state?.black, true);
  assert.equal(notified, 1);
  unsubscribe();
  current().receive({ type: 'state', state: liveState({ black: false }) });
  assert.equal(notified, 1);
});

test('coupure : nouveaux essais espacés, puis reprise avec le jeton', async () => {
  const { connection, current, clock, sockets } = ready();
  current().drop();
  assert.equal(connection.getSnapshot().phase, 'offline');
  assert.equal(connection.getSnapshot().role, 'operator', 'le rôle connu reste affiché pendant la coupure');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Couplet 1', 'le dernier état connu reste lisible');
  assert.equal((await connection.send('slide.next')).code, 'offline', 'mais aucune commande ne part');

  clock.advance(499);
  assert.equal(sockets.length, 1);
  clock.advance(1);
  assert.equal(sockets.length, 2);
  assert.equal(connection.getSnapshot().phase, 'connecting');

  // Le poste ne répond toujours pas : l'attente s'allonge, sans dépasser 5 s.
  current().drop();
  clock.advance(999);
  assert.equal(sockets.length, 2);
  clock.advance(1);
  assert.equal(sockets.length, 3);
  for (let i = 0; i < 6; i += 1) {
    current().drop();
    clock.advance(5000);
  }
  assert.equal(sockets.length, 9);

  current().receive(HELLO);
  assert.deepEqual(current().lastSent(), { type: 'auth', token: 'jeton-1' });
  current().receive({ type: 'authenticated', sessionId: 's9', role: 'operator', state: liveState({ slideIndex: 2 }) });
  assert.equal(connection.getSnapshot().phase, 'ready');

  // Après une reprise réussie, la prochaine coupure repart du délai court.
  current().drop();
  clock.advance(500);
  assert.equal(sockets.length, 10);
});

test('silence prolongé du poste : la liaison est considérée perdue', () => {
  const { connection, current, clock, sockets } = ready();
  const first = current();
  clock.advance(10000);
  assert.equal(first.sentOfType('ping').length, 1);
  first.receive({ type: 'pong' });
  clock.advance(10000);
  clock.advance(10000);
  assert.equal(connection.getSnapshot().phase, 'ready', 'un poste qui répond n’est pas coupé');
  assert.equal(first.closed, false);

  // Plus aucune réponse : coupure constatée au plus tard après 25 s de silence.
  clock.advance(10000);
  assert.equal(first.closed, true);
  assert.notEqual(connection.getSnapshot().phase, 'ready');
  clock.advance(500);
  assert.equal(sockets.length, 2);
});

test('autre version du protocole : arrêt net, sans nouvel essai', () => {
  const { connection, current, clock, sockets } = setup('jeton');
  connection.start();
  current().receive({ ...HELLO, version: 2 });
  assert.equal(connection.getSnapshot().phase, 'incompatible');
  assert.equal(current().closed, true);
  assert.equal(current().sent.length, 0, 'aucun jeton envoyé à un poste incompatible');
  clock.advance(60000);
  assert.equal(sockets.length, 1);
});

test('arrêt : plus de liaison ni d’essai programmé', () => {
  const { connection, current, clock, sockets } = ready();
  connection.stop();
  assert.equal(connection.getSnapshot().phase, 'stopped');
  assert.equal(current().closed, true);
  clock.advance(60000);
  assert.equal(sockets.length, 1);
});

// --- Messages du réseau -------------------------------------------------------------------------------

test('messages illisibles ou inconnus : ignorés sans casser la liaison', () => {
  const { connection, current } = ready();
  for (const raw of ['pas du json', '[]', '42', '{"type":"danse"}', '{"type":"state"}', '{"type":"paired","role":"roi"}']) {
    current().receive(raw);
  }
  current().receive(new Uint8Array([1, 2, 3]));
  assert.equal(connection.getSnapshot().phase, 'ready');
  assert.equal(connection.getSnapshot().state?.slideLabel, 'Couplet 1');
});

test('lecture d’un état incomplet : valeurs sûres par défaut', () => {
  const message = parseServerMessage('{"type":"state","state":{"serviceOpen":true,"slideIndex":"3","rundown":[{"title":"A"},7]}}');
  assert.ok(message !== null && message.type === 'state');
  assert.equal(message.state.serviceOpen, true);
  assert.equal(message.state.slideIndex, -1);
  assert.equal(message.state.black, false);
  assert.deepEqual(message.state.rundown, [{ title: 'A', kind: '', slideCount: 0, hidden: false }]);
  assert.deepEqual(message.state.media, { loaded: false, state: 'stopped', name: '' });
});

test('rôles : mêmes limites que le poste de régie', () => {
  assert.equal(roleAllows('operator', 'output.black'), true);
  assert.equal(roleAllows('operator', 'media.play'), true);
  assert.equal(roleAllows('assistant', 'slide.next'), true);
  assert.equal(roleAllows('assistant', 'slide.previous'), true);
  assert.equal(roleAllows('assistant', 'slide.goto'), false);
  assert.equal(roleAllows('assistant', 'output.black'), false);
  assert.equal(roleAllows('viewer', 'slide.next'), false);
  assert.equal(roleAllows('viewer', 'state.get'), true);
  assert.equal(roleAllows(null, 'state.get'), false);
});
