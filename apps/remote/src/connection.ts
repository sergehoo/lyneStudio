// Liaison avec le poste de régie : connexion, jumelage, reprise par jeton,
// commandes et reconnexion. Sans dépendance à React ni au navigateur : la
// socket, l'horloge et le stockage sont fournis par l'appelant, ce qui permet
// de l'essayer sous Node.
//
// Règle centrale : une commande n'est rapportée comme réussie qu'à réception
// de la confirmation du poste. Délai dépassé, liaison perdue ou réponse
// illisible valent échec.

import {
  PROTOCOL_NAME,
  PROTOCOL_VERSION,
  parseServerMessage,
  type CommandArgs,
  type CommandName,
  type LiveState,
  type Role,
  type ServerMessage,
} from './protocol.ts';

export type Phase =
  | 'connecting' // ouverture de la liaison
  | 'unpaired' // relié au poste, pas encore jumelé
  | 'pairing' // code envoyé, réponse attendue
  | 'awaiting-approval' // bon code : l'opérateur doit confirmer sur le poste
  | 'ready' // jumelé : les commandes sont possibles
  | 'offline' // liaison perdue, nouvel essai programmé
  | 'incompatible' // le poste parle une autre version du protocole
  | 'stopped';

export type NoticeCode =
  | 'pairing_failed'
  | 'pairing_locked'
  | 'pairing_refused'
  | 'pairing_expired'
  | 'session_ended'
  | 'revoked'
  | 'incompatible';

export interface Notice {
  code: NoticeCode;
  // Message du poste, s'il en a donné un.
  detail: string;
}

export type FailureCode = 'offline' | 'timeout' | 'connection_lost' | string;

export interface CommandOutcome {
  name: CommandName;
  ok: boolean;
  // Renseignés en cas d'échec uniquement.
  code: FailureCode;
  message: string;
  at: number;
}

export interface ConnectionSnapshot {
  phase: Phase;
  station: string;
  role: Role | null;
  state: LiveState | null;
  notice: Notice | null;
  pending: readonly CommandName[];
  lastOutcome: CommandOutcome | null;
}

// La liaison elle-même est fournie par l'appelant : WebSocket du navigateur
// ou de Node (voir webSocketTransport), ou doublure dans les essais.
export interface TransportHandlers {
  onMessage(data: unknown): void;
  onClose(): void;
}

export interface Transport {
  send(data: string): void;
  close(): void;
}

export type TransportFactory = (url: string, handlers: TransportHandlers) => Transport;

export const webSocketTransport: TransportFactory = (url, handlers) => {
  const socket = new WebSocket(url);
  socket.onmessage = (event) => handlers.onMessage(event.data);
  // Une erreur est toujours suivie de « close » : un seul signal suffit.
  socket.onclose = () => handlers.onClose();
  return {
    send: (data) => socket.send(data),
    close: () => {
      socket.onmessage = null;
      socket.onclose = null;
      socket.close();
    },
  };
};

export interface Clock {
  now(): number;
  setTimeout(callback: () => void, delayMs: number): unknown;
  clearTimeout(handle: unknown): void;
}

export interface TokenStore {
  load(): string | null;
  save(token: string): void;
  clear(): void;
}

export interface ConnectionOptions {
  url: string;
  createTransport: TransportFactory;
  tokens: TokenStore;
  clock?: Clock;
  commandTimeoutMs?: number;
  pingIntervalMs?: number;
  silenceLimitMs?: number;
}

const systemClock: Clock = {
  now: () => Date.now(),
  setTimeout: (callback, delayMs) => setTimeout(callback, delayMs),
  clearTimeout: (handle) => clearTimeout(handle as ReturnType<typeof setTimeout>),
};

const RETRY_DELAYS_MS = [500, 1000, 2000, 4000, 5000];

interface PendingCommand {
  name: CommandName;
  resolve: (outcome: CommandOutcome) => void;
  timer: unknown;
}

export class RemoteConnection {
  private readonly options: ConnectionOptions;
  private readonly clock: Clock;
  private readonly commandTimeoutMs: number;
  private readonly pingIntervalMs: number;
  private readonly silenceLimitMs: number;
  private readonly listeners = new Set<() => void>();
  private readonly pendingCommands = new Map<string, PendingCommand>();

  private socket: Transport | null = null;
  // Incrémenté à chaque ouverture ou abandon de liaison : les événements
  // d'une liaison abandonnée sont reconnus et ignorés.
  private generation = 0;
  private snapshot: ConnectionSnapshot = {
    phase: 'stopped',
    station: '',
    role: null,
    state: null,
    notice: null,
    pending: [],
    lastOutcome: null,
  };
  private nextCommandId = 1;
  private retryCount = 0;
  private retryTimer: unknown = null;
  private pingTimer: unknown = null;
  private lastMessageAt = 0;
  private helloReceived = false;

  constructor(options: ConnectionOptions) {
    this.options = options;
    this.clock = options.clock ?? systemClock;
    this.commandTimeoutMs = options.commandTimeoutMs ?? 4000;
    this.pingIntervalMs = options.pingIntervalMs ?? 10000;
    this.silenceLimitMs = options.silenceLimitMs ?? 25000;
  }

  // --- Observation (compatible avec useSyncExternalStore) -----------------------

  subscribe = (listener: () => void): (() => void) => {
    this.listeners.add(listener);
    return () => {
      this.listeners.delete(listener);
    };
  };

  getSnapshot = (): ConnectionSnapshot => this.snapshot;

  private update(changes: Partial<ConnectionSnapshot>): void {
    this.snapshot = { ...this.snapshot, ...changes };
    for (const listener of [...this.listeners]) listener();
  }

  // --- Cycle de vie -------------------------------------------------------------------

  start(): void {
    if (this.snapshot.phase !== 'stopped') return;
    this.retryCount = 0;
    this.open();
  }

  stop(): void {
    this.cancelRetry();
    this.failPending('connection_lost');
    this.dropSocket();
    this.update({ phase: 'stopped', role: null });
  }

  private open(): void {
    this.cancelRetry();
    this.helloReceived = false;
    this.update({ phase: 'connecting' });

    const generation = ++this.generation;
    this.lastMessageAt = this.clock.now();
    try {
      this.socket = this.options.createTransport(this.options.url, {
        onMessage: (data) => {
          if (this.generation !== generation) return;
          this.lastMessageAt = this.clock.now();
          if (typeof data !== 'string') return;
          const message = parseServerMessage(data);
          if (message !== null) this.handle(message);
        },
        onClose: () => {
          if (this.generation !== generation) return;
          this.socket = null;
          this.onConnectionLost();
        },
      });
    } catch {
      this.socket = null;
      this.scheduleRetry();
      return;
    }
    this.schedulePing(generation);
  }

  private dropSocket(): void {
    const socket = this.socket;
    this.socket = null;
    this.generation += 1;
    if (this.pingTimer !== null) {
      this.clock.clearTimeout(this.pingTimer);
      this.pingTimer = null;
    }
    if (socket !== null) {
      try {
        socket.close();
      } catch {
        // déjà fermée
      }
    }
  }

  private onConnectionLost(): void {
    if (this.pingTimer !== null) {
      this.clock.clearTimeout(this.pingTimer);
      this.pingTimer = null;
    }
    this.failPending('connection_lost');
    if (this.snapshot.phase === 'stopped' || this.snapshot.phase === 'incompatible') return;
    this.scheduleRetry();
  }

  private scheduleRetry(): void {
    const delay = RETRY_DELAYS_MS[Math.min(this.retryCount, RETRY_DELAYS_MS.length - 1)] ?? 5000;
    this.retryCount += 1;
    // Le rôle et le dernier état connus restent affichés (grisés) pendant la
    // coupure ; ils seront confirmés ou retirés à la reconnexion.
    this.update({ phase: 'offline' });
    this.retryTimer = this.clock.setTimeout(() => {
      this.retryTimer = null;
      this.open();
    }, delay);
  }

  private cancelRetry(): void {
    if (this.retryTimer !== null) {
      this.clock.clearTimeout(this.retryTimer);
      this.retryTimer = null;
    }
  }

  // Un téléphone peut perdre le Wi-Fi sans que la socket se ferme : on sonde
  // le poste, et un silence prolongé vaut coupure.
  private schedulePing(generation: number): void {
    this.pingTimer = this.clock.setTimeout(() => {
      if (this.generation !== generation) return;
      if (this.clock.now() - this.lastMessageAt >= this.silenceLimitMs) {
        this.dropSocket();
        this.onConnectionLost();
        return;
      }
      if (this.helloReceived) this.transmit({ type: 'ping' });
      this.schedulePing(generation);
    }, this.pingIntervalMs);
  }

  private transmit(message: Record<string, unknown>): boolean {
    if (this.socket === null) return false;
    try {
      this.socket.send(JSON.stringify(message));
      return true;
    } catch {
      return false;
    }
  }

  // --- Messages du poste -------------------------------------------------------------------

  private handle(message: ServerMessage): void {
    switch (message.type) {
      case 'hello': {
        if (message.protocol !== PROTOCOL_NAME || message.version !== PROTOCOL_VERSION) {
          this.update({
            phase: 'incompatible',
            station: message.station,
            notice: { code: 'incompatible', detail: `${message.protocol} v${message.version}` },
          });
          this.dropSocket();
          return;
        }
        this.helloReceived = true;
        this.retryCount = 0;
        const token = this.options.tokens.load();
        if (token !== null && token !== '') {
          this.update({ station: message.station });
          this.transmit({ type: 'auth', token });
        } else {
          this.update({ phase: 'unpaired', station: message.station });
        }
        return;
      }

      case 'pairing_pending':
        this.update({ phase: 'awaiting-approval', notice: null });
        return;

      case 'paired':
        this.options.tokens.save(message.token);
        this.update({ phase: 'ready', role: message.role, state: message.state, notice: null });
        return;

      case 'authenticated':
        this.update({ phase: 'ready', role: message.role, state: message.state, notice: null });
        return;

      case 'state':
        if (this.snapshot.phase === 'ready') this.update({ state: message.state });
        return;

      case 'result': {
        const pending = this.pendingCommands.get(message.id);
        if (pending === undefined) return; // réponse tardive : déjà rapportée comme échec
        const stateChange = message.state !== null ? { state: message.state } : {};
        this.settle(message.id, message.ok, message.error?.code ?? 'refused', message.error?.message ?? '', stateChange);
        return;
      }

      case 'error':
        this.handleError(message.error.code, message.error.message);
        return;

      case 'revoked':
        // L'opérateur a retiré cet appareil : le jeton ne vaut plus rien. On
        // repart d'une liaison neuve, qui mènera à la saisie d'un code.
        this.options.tokens.clear();
        this.failPending('connection_lost');
        this.dropSocket();
        this.update({ role: null, state: null, notice: { code: 'revoked', detail: '' } });
        this.retryCount = 0;
        this.open();
        return;

      case 'pong':
        return;
    }
  }

  private handleError(code: string, detail: string): void {
    switch (code) {
      case 'auth_failed':
        // Jeton inconnu du poste (régie redémarrée ou session révoquée).
        this.options.tokens.clear();
        this.update({ phase: 'unpaired', role: null, state: null, notice: { code: 'session_ended', detail } });
        return;
      case 'pairing_failed':
      case 'pairing_locked':
        this.update({ phase: 'unpaired', notice: { code, detail } });
        return;
      case 'pairing_refused':
      case 'pairing_expired':
        // Le poste ferme ensuite la liaison ; la reconnexion ramène à la saisie du code.
        this.update({ phase: 'unpaired', notice: { code, detail } });
        return;
      default:
        return;
    }
  }

  // --- Jumelage ----------------------------------------------------------------------------------

  pair(code: string, deviceName: string): boolean {
    if (this.snapshot.phase !== 'unpaired') return false;
    if (!this.transmit({ type: 'pair', code, name: deviceName })) return false;
    this.update({ phase: 'pairing', notice: null });
    return true;
  }

  // Abandonne une demande de jumelage en attente et repart d'une liaison neuve.
  cancelPairing(): void {
    if (this.snapshot.phase !== 'pairing' && this.snapshot.phase !== 'awaiting-approval') return;
    this.dropSocket();
    this.update({ notice: null });
    this.retryCount = 0;
    this.open();
  }

  // Oublie le jeton de cet appareil : il faudra le jumeler de nouveau.
  forget(): void {
    this.options.tokens.clear();
    this.failPending('connection_lost');
    this.dropSocket();
    this.update({ role: null, state: null, notice: null, lastOutcome: null });
    if (this.snapshot.phase !== 'stopped') {
      this.retryCount = 0;
      this.open();
    }
  }

  dismissNotice(): void {
    if (this.snapshot.notice !== null) this.update({ notice: null });
  }

  dismissOutcome(): void {
    if (this.snapshot.lastOutcome !== null) this.update({ lastOutcome: null });
  }

  // --- Commandes ------------------------------------------------------------------------------------

  send(name: CommandName, args: CommandArgs = {}): Promise<CommandOutcome> {
    if (this.snapshot.phase !== 'ready' || this.socket === null) {
      const outcome = this.outcome(name, false, 'offline', '');
      this.update({ lastOutcome: outcome });
      return Promise.resolve(outcome);
    }

    const id = String(this.nextCommandId++);
    return new Promise<CommandOutcome>((resolve) => {
      const timer = this.clock.setTimeout(() => this.settle(id, false, 'timeout', ''), this.commandTimeoutMs);
      this.pendingCommands.set(id, { name, resolve, timer });
      this.update({ pending: this.pendingNames() });
      if (!this.transmit({ type: 'command', id, name, args })) this.settle(id, false, 'connection_lost', '');
    });
  }

  private outcome(name: CommandName, ok: boolean, code: FailureCode, message: string): CommandOutcome {
    return { name, ok, code: ok ? '' : code, message: ok ? '' : message, at: this.clock.now() };
  }

  private pendingNames(): CommandName[] {
    return [...this.pendingCommands.values()].map((pending) => pending.name);
  }

  private settle(id: string, ok: boolean, code: FailureCode, message: string, extra: Partial<ConnectionSnapshot> = {}): void {
    const pending = this.pendingCommands.get(id);
    if (pending === undefined) return;
    this.pendingCommands.delete(id);
    this.clock.clearTimeout(pending.timer);
    const outcome = this.outcome(pending.name, ok, code, message);
    this.update({ ...extra, pending: this.pendingNames(), lastOutcome: outcome });
    pending.resolve(outcome);
  }

  private failPending(code: FailureCode): void {
    for (const id of [...this.pendingCommands.keys()]) this.settle(id, false, code, '');
  }
}
