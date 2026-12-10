// Essais de bout en bout : le client de la télécommande (le même code que dans
// la page) face au VRAI serveur de contrôle de Lyne Studio, lancé par l'hôte
// d'essai « lyne-control-testhost » (cible CMake du même nom).
//
//     pnpm e2e
//     LYNE_TESTHOST=/chemin/vers/lyne-control-testhost pnpm e2e
//
// Deux parcours : sur ce poste (boucle locale), puis en liaison chiffrée avec
// une autorité de TEST fabriquée à la volée — vérification TLS complète, rien
// n'est désactivé. Sans hôte d'essai ou sans openssl, l'essai concerné est
// marqué « non essayé » avec la raison.

import assert from 'node:assert/strict';
import { execFileSync, spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { existsSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { createInterface } from 'node:readline';
import { test } from 'node:test';
import tls from 'node:tls';
import { fileURLToPath } from 'node:url';

import {
  RemoteConnection,
  webSocketTransport,
  type ConnectionSnapshot,
  type Transport,
  type TransportFactory,
  type TransportHandlers,
} from '../src/connection.ts';
import { MemoryIdentityStore, type StoredIdentity } from '../src/identity.ts';

const here = dirname(fileURLToPath(import.meta.url));
const hostPath =
  process.env.LYNE_TESTHOST ?? resolve(here, '../../../build/macos-debug/apps/studio/tests/lyne-control-testhost');
const distDir = resolve(here, '../dist');
const DETAILS = { name: 'Téléphone de l’essai', platform: 'Node' };

type HostEvent = Record<string, unknown> & { event: string };

// Pilote l'hôte d'essai : commandes sur son entrée, événements JSON sur sa sortie.
class Host {
  readonly events: HostEvent[] = [];
  private readonly child: ChildProcessWithoutNullStreams;
  private readonly watchers = new Set<() => void>();

  constructor(args: string[]) {
    this.child = spawn(hostPath, args, { env: { ...process.env, QT_QPA_PLATFORM: 'offscreen' } });
    createInterface({ input: this.child.stdout }).on('line', (line) => {
      try {
        const event = JSON.parse(line) as HostEvent;
        if (typeof event.event === 'string') {
          this.events.push(event);
          for (const watcher of [...this.watchers]) watcher();
        }
      } catch {
        // ligne de journal : ignorée
      }
    });
  }

  // Premier événement de ce nom à partir de la position donnée.
  waitFor(name: string, from = 0, timeoutMs = 6000): Promise<HostEvent> {
    return new Promise((resolvePromise, reject) => {
      const check = (): boolean => {
        const found = this.events.slice(from).find((event) => event.event === name);
        if (found === undefined) return false;
        clearTimeout(timer);
        this.watchers.delete(check);
        resolvePromise(found);
        return true;
      };
      const timer = setTimeout(() => {
        this.watchers.delete(check);
        const fatal = this.events.find((event) => event.event === 'fatal');
        reject(new Error(`hôte d'essai : événement « ${name} » non reçu${fatal ? ` (${String(fatal.error)})` : ''}`));
      }, timeoutMs);
      if (!check()) this.watchers.add(check);
    });
  }

  async command(line: string): Promise<boolean> {
    const from = this.events.length;
    this.child.stdin.write(`${line}\n`);
    const done = await this.waitFor('done', from);
    return done.ok === true;
  }

  // Jumelage actuellement proposé par le poste (secret du QR code et code de secours).
  pairing(): { pairingId: string; secret: string; code: string } {
    const last = this.events.filter((event) => event.event === 'pairing' || event.event === 'listening').at(-1);
    return { pairingId: String(last?.pairingId ?? ''), secret: String(last?.secret ?? ''), code: String(last?.code ?? '') };
  }

  // Nombre de fois où le poste a changé de diapositive ou d'état (pour compter les applications réelles).
  stateEvents(): HostEvent[] {
    return this.events.filter((event) => event.event === 'state');
  }

  stop(): Promise<void> {
    return new Promise((resolvePromise) => {
      this.child.once('exit', () => resolvePromise());
      this.child.stdin.end(); // l'hôte s'arrête quand son entrée se ferme
      setTimeout(() => this.child.kill(), 2000).unref();
    });
  }
}

function until(
  connection: RemoteConnection,
  predicate: (snapshot: ConnectionSnapshot) => boolean,
  what: string,
  timeoutMs = 6000,
): Promise<ConnectionSnapshot> {
  return new Promise((resolvePromise, reject) => {
    const check = (): boolean => {
      const snapshot = connection.getSnapshot();
      if (!predicate(snapshot)) return false;
      clearTimeout(timer);
      unsubscribe();
      resolvePromise(snapshot);
      return true;
    };
    const timer = setTimeout(() => {
      unsubscribe();
      const now = connection.getSnapshot();
      reject(new Error(`télécommande : « ${what} » non atteint (phase ${now.phase}, avis ${now.notice?.code ?? 'aucun'})`));
    }, timeoutMs);
    const unsubscribe = connection.subscribe(() => void check());
    check();
  });
}

const pause = (ms: number) => new Promise<void>((resolvePromise) => setTimeout(resolvePromise, ms));

// Ce que le stockage garde pour l'appareil (lu par une fonction, pour que le
// compilateur ne fige pas le type après une assertion).
function kept(store: MemoryIdentityStore): StoredIdentity | null {
  return store.stored;
}

// Transport réel, avec la possibilité de simuler une coupure réseau côté appareil.
function cuttableTransport(): { factory: TransportFactory; cut: () => void } {
  let current: { transport: Transport; handlers: TransportHandlers } | null = null;
  return {
    factory: (url, handlers) => {
      const transport = webSocketTransport(url, handlers);
      current = { transport, handlers };
      return transport;
    },
    cut: () => {
      const active = current;
      current = null;
      active?.transport.close();
      active?.handlers.onClose();
    },
  };
}

const hostMissing = existsSync(hostPath) ? false : `hôte d'essai absent (${hostPath}) : compilez la cible lyne-control-testhost`;

test('sur ce poste : jumelage approuvé, signature du défi, capacités, idempotence, révocation, persistance', { skip: hostMissing }, async () => {
  const servesPage = existsSync(resolve(distDir, 'index.html'));
  const data = mkdtempSync(join(tmpdir(), 'lyne-e2e-'));
  const host = new Host([...(servesPage ? ['--remote-dir', distDir] : []), '--data-dir', data]);
  const identity = new MemoryIdentityStore();
  const link = cuttableTransport();
  let connection: RemoteConnection | null = null;

  try {
    const listening = await host.waitFor('listening');
    const wsPort = listening.wsPort as number;
    assert.ok(wsPort > 0);
    assert.equal(listening.secure, false);

    // La page est servie par le poste et annonce où joindre le serveur de contrôle, sans rien de secret.
    if (servesPage) {
      const httpPort = listening.httpPort as number;
      const index = await fetch(`http://127.0.0.1:${httpPort}/`);
      assert.equal(index.status, 200);
      assert.match(await index.text(), /Lyne Remote/);
      assert.match(index.headers.get('content-security-policy') ?? '', new RegExp(`connect-src 'self' ws://127\\.0\\.0\\.1:${wsPort}`));
      const rawConfig = await (await fetch(`http://127.0.0.1:${httpPort}/config.json`)).text();
      const config = JSON.parse(rawConfig) as { ws_port: number; protocol_version: number; secure: boolean };
      assert.equal(config.ws_port, wsPort);
      assert.equal(config.protocol_version, 2);
      assert.equal(config.secure, false);
      assert.equal(rawConfig.includes(host.pairing().secret), false);
      assert.equal((await fetch(`http://127.0.0.1:${httpPort}/absent.js`)).status, 404);
    }

    connection = new RemoteConnection({
      url: `ws://127.0.0.1:${wsPort}`,
      createTransport: link.factory,
      identity,
      commandTimeoutMs: 4000,
    });
    connection.start();
    await until(connection, (snapshot) => snapshot.phase === 'unpaired', 'poste joint');
    assert.equal((await connection.send('show.next')).status, 'offline', 'rien ne part avant le jumelage');

    // --- Mauvais code : refusé avec le motif du poste ----------------------------------
    await connection.pairWithCode(host.pairing().code === '000000' ? '111111' : '000000', DETAILS);
    const refused = await until(connection, (snapshot) => snapshot.notice !== null, 'refus du mauvais code');
    assert.equal(refused.notice?.code, 'pairing_failed');
    assert.equal(refused.phase, 'unpaired');

    // --- Secret du QR code : attente de l'approbation, puis rôle Assistant ------------------
    let from = host.events.length;
    const offered = host.pairing();
    assert.equal(await connection.pairWithSecret(offered.pairingId, offered.secret, DETAILS), true);
    await until(connection, (snapshot) => snapshot.phase === 'awaiting-approval', 'attente de l’approbation');
    const request = await host.waitFor('request', from);
    assert.equal(request.name, DETAILS.name);
    assert.equal(request.platform, 'Node');
    assert.equal(kept(identity)?.deviceId ?? null, null);

    assert.equal(await host.command('approve assistant'), true);
    const assistant = await until(connection, (snapshot) => snapshot.phase === 'ready' && snapshot.state !== null, 'jumelage approuvé');
    assert.equal(assistant.role, 'assistant');
    assert.ok(assistant.scopes.includes('show.navigate') && !assistant.scopes.includes('show.jump'));
    assert.ok((kept(identity)?.deviceId ?? '').length > 10);
    assert.equal(assistant.state?.serviceName, 'Service d\'essai');
    assert.equal(assistant.state?.itemTitle, 'Chant d\'ouverture');
    assert.equal(assistant.state?.slideLabel, 'Couplet 1');
    assert.equal(assistant.state?.rundown.length, 3);
    assert.equal(assistant.state?.rundown[1]?.slideCount, 3);
    assert.ok(assistant.revision >= 1);

    // L'assistant avance ; le poste confirme après application et la révision avance.
    const next = await connection.send('show.next');
    assert.equal(next.status, 'applied');
    assert.equal(connection.getSnapshot().state?.slideLabel, 'Refrain');
    assert.equal(connection.getSnapshot().revision, assistant.revision + 1);
    // … mais n'efface rien : refus du poste, état inchangé.
    const clear = await connection.send('output.clear_text', { on: true });
    assert.equal(clear.status, 'rejected');
    assert.equal(clear.code, 'forbidden');
    assert.ok(clear.message.length > 0);
    assert.equal(connection.getSnapshot().state?.textCleared, false);

    // --- Résultat perdu dans une coupure : la commande n'est appliquée qu'une fois --------------
    const movesBefore = host.stateEvents().length;
    const lost = connection.send('show.next');
    link.cut(); // la liaison tombe aussitôt : aucune réponse ne nous parviendra par elle
    assert.deepEqual(connection.getSnapshot().pending, ['show.next'], 'ni réussie ni échouée : en attente');
    // L'appareil se reconnecte en signant un défi et représente la même commande, avec la même clé.
    const outcome = await lost;
    assert.equal(outcome.status, 'applied', 'après reconnexion, le poste confirme');
    await until(connection, (snapshot) => snapshot.phase === 'ready' && snapshot.state?.slideLabel === 'Couplet 2', 'reconnexion sans nouveau jumelage');
    await pause(200);
    assert.equal(host.stateEvents().length, movesBefore + 1, 'une seule avance sur le poste, que la première soit passée ou non');

    // --- Capacités élargies depuis le poste : effet immédiat -----------------------------------------
    assert.equal(await host.command('role operator'), true);
    await until(connection, (snapshot) => snapshot.scopes.includes('show.jump'), 'capacités mises à jour');
    assert.equal(connection.getSnapshot().role, 'operator');
    assert.equal((await connection.send('output.black', { on: true })).status, 'applied');
    assert.equal(connection.getSnapshot().state?.black, true);

    // Un changement fait sur le poste arrive sans rien demander.
    assert.equal(await host.command('black off'), true);
    await until(connection, (snapshot) => snapshot.state?.black === false, 'diffusion de l’état');

    assert.equal((await connection.send('show.goto', { item: 2, slide: 0 })).status, 'applied');
    assert.equal(connection.getSnapshot().state?.itemTitle, 'Annonces');
    assert.equal(connection.getSnapshot().state?.hasNext, false);

    // Refus du poste rapportés tels quels : jamais de faux succès.
    const atEnd = await connection.send('show.next');
    assert.equal(atEnd.status, 'rejected');
    assert.equal(atEnd.code, 'at_end');
    assert.equal((await connection.send('media.play')).code, 'no_media');
    assert.equal((await connection.send('show.goto', { item: 99, slide: 0 })).code, 'out_of_range');
    assert.equal(connection.getSnapshot().state?.itemTitle, 'Annonces');

    // --- Le poste redémarre son serveur : l'appareil reste autorisé -------------------------------------
    const deviceId = kept(identity)?.deviceId;
    assert.equal(await host.command('stop'), true);
    await until(connection, (snapshot) => snapshot.phase === 'offline' || snapshot.phase === 'connecting', 'coupure constatée');
    assert.equal((await connection.send('show.previous')).status, 'offline');
    assert.equal(await host.command(`start ${wsPort}`), true);
    const back = await until(connection, (snapshot) => snapshot.phase === 'ready', 'reconnexion après redémarrage', 12000);
    assert.equal(back.role, 'operator', 'le rôle est resté attaché à l’appareil');
    assert.equal(kept(identity)?.deviceId, deviceId, 'aucun nouveau jumelage');
    assert.equal((await connection.send('show.previous')).status, 'applied');

    // --- Révocation depuis le poste : effet immédiat, clé détruite ----------------------------------------
    assert.equal(await host.command('revoke'), true);
    const revoked = await until(connection, (snapshot) => snapshot.phase === 'unpaired', 'retour au jumelage');
    assert.equal(revoked.notice?.code, 'revoked');
    assert.equal(kept(identity), null);
    assert.equal((await connection.send('show.next')).status, 'offline');

    // --- Nouveau jumelage par le code de secours, avec une clé neuve ----------------------------------------
    from = host.events.length;
    assert.equal(await connection.pairWithCode(host.pairing().code, DETAILS), true);
    await host.waitFor('request', from);
    assert.equal(await host.command('approve viewer'), true);
    const viewer = await until(connection, (snapshot) => snapshot.phase === 'ready', 'second jumelage');
    assert.equal(viewer.role, 'viewer');
    assert.notEqual(kept(identity)?.deviceId, deviceId);
    assert.equal((await connection.send('show.next')).code, 'forbidden');
    assert.equal((await connection.send('state.get')).status, 'applied');
  } finally {
    connection?.stop();
    await host.stop();
    rmSync(data, { recursive: true, force: true });
  }
});

// --- Liaison chiffrée --------------------------------------------------------------------------------

function openssl(cwd: string, args: string[]): void {
  execFileSync('openssl', args, { cwd, stdio: 'pipe' });
}

// Autorité de TEST et certificat de serveur pour « localhost », valables trois jours.
function makeTestPki(): string | null {
  try {
    const dir = mkdtempSync(join(tmpdir(), 'lyne-pki-'));
    writeFileSync(
      join(dir, 'pki.cnf'),
      '[req]\ndistinguished_name = dn\nprompt = no\n[dn]\nCN = Lyne - autorite de TEST\n' +
        '[v3_ca]\nbasicConstraints = critical, CA:TRUE\nkeyUsage = critical, keyCertSign, cRLSign\nsubjectKeyIdentifier = hash\n' +
        '[v3_server]\nbasicConstraints = critical, CA:FALSE\nkeyUsage = critical, digitalSignature, keyEncipherment\n' +
        'extendedKeyUsage = serverAuth\nsubjectAltName = DNS:localhost\n',
    );
    writeFileSync(join(dir, 'server.cnf'), '[req]\ndistinguished_name = dn\nprompt = no\n[dn]\nCN = localhost\n');
    openssl(dir, ['req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'ca.key', '-out', 'ca.pem', '-days', '3', '-sha256',
                  '-config', 'pki.cnf', '-extensions', 'v3_ca']);
    openssl(dir, ['req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'server.key', '-out', 'server.csr', '-config', 'server.cnf']);
    openssl(dir, ['x509', '-req', '-in', 'server.csr', '-CA', 'ca.pem', '-CAkey', 'ca.key', '-CAcreateserial', '-out', 'server.pem',
                  '-days', '3', '-sha256', '-extfile', 'pki.cnf', '-extensions', 'v3_server']);
    return dir;
  } catch {
    return null;
  }
}

const canSetAuthorities = typeof tls.setDefaultCACertificates === 'function';
const tlsSkip = hostMissing !== false ? hostMissing : canSetAuthorities ? false : 'cette version de Node ne permet pas de déclarer une autorité de test';

test('liaison chiffrée : refusée sans autorité reconnue, complète avec elle, jamais en clair', { skip: tlsSkip }, async (context) => {
  const pki = makeTestPki();
  if (pki === null) {
    context.skip('openssl indisponible : autorité de test non créée');
    return;
  }
  const servesPage = existsSync(resolve(distDir, 'index.html'));
  const host = new Host([
    ...(servesPage ? ['--remote-dir', distDir] : []),
    '--lan', '--tls-cert', join(pki, 'server.pem'), '--tls-key', join(pki, 'server.key'), '--tls-host', 'localhost',
    '--tls-ca', join(pki, 'ca.pem'),
  ]);
  const connections: RemoteConnection[] = [];
  const connect = (url: string): RemoteConnection => {
    const connection = new RemoteConnection({ url, createTransport: webSocketTransport, identity: new MemoryIdentityStore(), commandTimeoutMs: 4000 });
    connections.push(connection);
    connection.start();
    return connection;
  };

  try {
    const listening = await host.waitFor('listening');
    const wsPort = listening.wsPort as number;
    assert.equal(listening.secure, true);
    assert.equal(listening.address, `wss://localhost:${wsPort}`);

    // 1. Un client qui ne reconnaît pas l'autorité refuse le certificat : aucune liaison, aucun salut.
    const distrustful = connect(`wss://localhost:${wsPort}`);
    await pause(1200);
    assert.notEqual(distrustful.getSnapshot().phase, 'unpaired');
    assert.equal(distrustful.getSnapshot().station, '');
    distrustful.stop();

    // 2. Un client en clair sur le port chiffré n'obtient rien non plus : pas de repli.
    const plain = connect(`ws://localhost:${wsPort}`);
    await pause(1200);
    assert.notEqual(plain.getSnapshot().phase, 'unpaired');
    assert.equal(plain.getSnapshot().station, '');
    plain.stop();

    // 3. L'autorité de test est déclarée à ce processus (comme un certificat reconnu le serait
    //    d'office sur un téléphone) : vérification complète de la chaîne et du nom.
    tls.setDefaultCACertificates([...tls.getCACertificates('default'), readFileSync(join(pki, 'ca.pem'), 'utf8')]);

    if (servesPage) {
      const httpPort = listening.httpPort as number;
      const response = await fetch(`https://localhost:${httpPort}/config.json`);
      assert.equal(response.status, 200);
      assert.match(response.headers.get('strict-transport-security') ?? '', /max-age=/);
      const config = (await response.json()) as { secure: boolean; ws_port: number };
      assert.equal(config.secure, true);
      assert.equal(config.ws_port, wsPort);
      // La page n'est pas servie sous un autre nom, même en chiffré.
      await assert.rejects(fetch(`https://127.0.0.1:${httpPort}/config.json`));
    }

    const phone = connect(`wss://localhost:${wsPort}`);
    const joined = await until(phone, (snapshot) => snapshot.phase === 'unpaired', 'poste joint en liaison chiffrée');
    assert.equal(joined.secure, true);

    const from = host.events.length;
    const offered = host.pairing();
    assert.equal(await phone.pairWithSecret(offered.pairingId, offered.secret, DETAILS), true);
    await host.waitFor('request', from);
    assert.equal(await host.command('approve operator'), true);
    await until(phone, (snapshot) => snapshot.phase === 'ready' && snapshot.state !== null, 'jumelage approuvé en liaison chiffrée');
    assert.equal((await phone.send('show.next')).status, 'applied');
    assert.equal(phone.getSnapshot().state?.slideLabel, 'Refrain');
  } finally {
    for (const connection of connections) connection.stop();
    await host.stop();
    rmSync(pki, { recursive: true, force: true });
  }
});
