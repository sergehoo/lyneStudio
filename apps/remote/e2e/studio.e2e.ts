// Essai de bout en bout : le client de protocole de la télécommande (le même
// code que dans la page) face au VRAI serveur de contrôle de Lyne Studio,
// lancé par l'hôte d'essai « lyne-control-testhost » (cible CMake du même nom).
//
//     pnpm e2e
//     LYNE_TESTHOST=/chemin/vers/lyne-control-testhost pnpm e2e
//
// Sans hôte d'essai compilé, l'essai est marqué « non essayé » avec la raison.

import assert from 'node:assert/strict';
import { spawn, type ChildProcessWithoutNullStreams } from 'node:child_process';
import { existsSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { createInterface } from 'node:readline';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

import { RemoteConnection, webSocketTransport, type ConnectionSnapshot, type TokenStore } from '../src/connection.ts';

const here = dirname(fileURLToPath(import.meta.url));
const hostPath =
  process.env.LYNE_TESTHOST ?? resolve(here, '../../../build/macos-debug/apps/studio/tests/lyne-control-testhost');
const distDir = resolve(here, '../dist');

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
  waitFor(name: string, from = 0, timeoutMs = 5000): Promise<HostEvent> {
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
        reject(new Error(`hôte d'essai : événement « ${name} » non reçu`));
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

  lastCode(): string {
    const pairing = this.events.filter((event) => event.event === 'pairing' || event.event === 'listening').at(-1);
    return typeof pairing?.code === 'string' ? pairing.code : '';
  }

  stop(): Promise<void> {
    return new Promise((resolvePromise) => {
      this.child.once('exit', () => resolvePromise());
      this.child.stdin.end(); // l'hôte s'arrête quand son entrée se ferme
      setTimeout(() => this.child.kill(), 2000).unref();
    });
  }
}

class MemoryTokens implements TokenStore {
  value: string | null = null;
  load = (): string | null => this.value;
  save = (token: string): void => {
    this.value = token;
  };
  clear = (): void => {
    this.value = null;
  };
}

function until(
  connection: RemoteConnection,
  predicate: (snapshot: ConnectionSnapshot) => boolean,
  what: string,
  timeoutMs = 5000,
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
      reject(new Error(`télécommande : « ${what} » non atteint (phase ${connection.getSnapshot().phase})`));
    }, timeoutMs);
    const unsubscribe = connection.subscribe(() => void check());
    check();
  });
}

const skipReason = existsSync(hostPath) ? false : `hôte d'essai absent (${hostPath}) : compilez la cible lyne-control-testhost`;

test('télécommande ↔ Lyne Studio : jumelage confirmé, rôles, commandes, révocation, coupure', { skip: skipReason }, async () => {
  const servesPage = existsSync(resolve(distDir, 'index.html'));
  const host = new Host(servesPage ? ['--remote-dir', distDir] : []);
  const tokens = new MemoryTokens();
  let connection: RemoteConnection | null = null;

  try {
    const listening = await host.waitFor('listening');
    const wsPort = listening.wsPort as number;
    assert.ok(wsPort > 0);

    // La page est servie par le poste et annonce le port du serveur de contrôle.
    if (servesPage) {
      const httpPort = listening.httpPort as number;
      const index = await fetch(`http://127.0.0.1:${httpPort}/`);
      assert.equal(index.status, 200);
      assert.match(await index.text(), /Lyne Remote/);
      const config = (await (await fetch(`http://127.0.0.1:${httpPort}/config.json`)).json()) as { wsPort: number };
      assert.equal(config.wsPort, wsPort);
      assert.equal((await fetch(`http://127.0.0.1:${httpPort}/absent.js`)).status, 404);
    }

    connection = new RemoteConnection({
      url: `ws://127.0.0.1:${wsPort}`,
      createTransport: webSocketTransport,
      tokens,
      commandTimeoutMs: 3000,
    });
    connection.start();
    await until(connection, (snapshot) => snapshot.phase === 'unpaired', 'poste joint');

    // --- Mauvais code : refusé, avec le motif du poste ---------------------------------
    const goodCode = host.lastCode();
    connection.pair(goodCode === '000000' ? '111111' : '000000', 'Essai');
    const refused = await until(connection, (snapshot) => snapshot.notice !== null, 'refus du mauvais code');
    assert.equal(refused.notice?.code, 'pairing_failed');
    assert.equal(refused.phase, 'unpaired');

    // --- Bon code : attente de la confirmation, puis rôle Assistant -------------------------
    let from = host.events.length;
    connection.pair(host.lastCode(), 'Tablette de l’assistant');
    await until(connection, (snapshot) => snapshot.phase === 'awaiting-approval', 'attente de confirmation');
    const request = await host.waitFor('request', from);
    assert.equal(request.name, 'Tablette de l’assistant');
    assert.equal(tokens.value, null);
    assert.equal((await connection.send('slide.next')).code, 'offline', 'rien ne part avant la confirmation');

    assert.equal(await host.command('approve assistant'), true);
    const assistant = await until(connection, (snapshot) => snapshot.phase === 'ready', 'jumelage confirmé');
    assert.equal(assistant.role, 'assistant');
    assert.ok(tokens.value !== null && tokens.value.length >= 32);
    assert.equal(assistant.state?.serviceName, 'Service d\'essai');
    assert.equal(assistant.state?.itemTitle, 'Chant d\'ouverture');
    assert.equal(assistant.state?.slideLabel, 'Couplet 1');
    assert.equal(assistant.state?.rundown.length, 3);
    assert.equal(assistant.state?.rundown[0]?.kind, 'section');

    // L'assistant avance ; le poste confirme et l'état suit.
    const next = await connection.send('slide.next');
    assert.equal(next.ok, true);
    assert.equal(connection.getSnapshot().state?.slideLabel, 'Refrain');
    // … mais ne peut pas couper l'image : refus du poste, état inchangé.
    const black = await connection.send('output.black', { on: true });
    assert.equal(black.ok, false);
    assert.equal(black.code, 'forbidden');
    assert.ok(black.message.length > 0);
    assert.equal(connection.getSnapshot().state?.black, false);

    // --- Reprise par jeton après une coupure côté télécommande ----------------------------------
    connection.stop();
    connection.start();
    const resumed = await until(connection, (snapshot) => snapshot.phase === 'ready', 'reprise par jeton');
    assert.equal(resumed.role, 'assistant', 'le rôle reste attaché au jeton');
    assert.equal(resumed.state?.slideLabel, 'Refrain');

    // --- Révocation depuis le poste ---------------------------------------------------------------
    assert.equal(await host.command('revoke'), true);
    const revoked = await until(connection, (snapshot) => snapshot.phase === 'unpaired', 'retour au jumelage');
    assert.equal(revoked.notice?.code, 'revoked');
    assert.equal(tokens.value, null);

    // --- Nouveau jumelage, rôle Régisseur -------------------------------------------------------------
    from = host.events.length;
    connection.pair(host.lastCode(), 'Téléphone du régisseur');
    await host.waitFor('request', from);
    assert.equal(await host.command('approve operator'), true);
    const operator = await until(connection, (snapshot) => snapshot.phase === 'ready', 'second jumelage');
    assert.equal(operator.role, 'operator');

    assert.equal((await connection.send('output.black', { on: true })).ok, true);
    assert.equal(connection.getSnapshot().state?.black, true);

    // Un changement fait sur le poste arrive sans rien demander.
    assert.equal(await host.command('black off'), true);
    await until(connection, (snapshot) => snapshot.state?.black === false, 'diffusion de l’état');

    assert.equal((await connection.send('slide.goto', { item: 2, slide: 0 })).ok, true);
    assert.equal(connection.getSnapshot().state?.itemTitle, 'Annonces');
    assert.equal(connection.getSnapshot().state?.hasNext, false);

    // Refus du poste rapportés tels quels : jamais de faux succès.
    const atEnd = await connection.send('slide.next');
    assert.equal(atEnd.ok, false);
    assert.equal(atEnd.code, 'at_end');
    const noMedia = await connection.send('media.play');
    assert.equal(noMedia.ok, false);
    assert.equal(noMedia.code, 'no_media');
    const outOfRange = await connection.send('slide.goto', { item: 99, slide: 0 });
    assert.equal(outOfRange.code, 'out_of_range');
    assert.equal(connection.getSnapshot().state?.itemTitle, 'Annonces');

    // --- Arrêt du serveur : la télécommande le voit et n'envoie plus rien ---------------------------------
    assert.equal(await host.command('stop'), true);
    await until(connection, (snapshot) => snapshot.phase === 'offline' || snapshot.phase === 'connecting', 'coupure constatée');
    const afterCut = await connection.send('slide.previous');
    assert.equal(afterCut.ok, false);
    assert.equal(afterCut.code, 'offline');
  } finally {
    connection?.stop();
    await host.stop();
  }
});
