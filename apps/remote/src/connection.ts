// Liaison avec le poste de régie, protocole 2 : connexion, jumelage, preuve
// d'identité par signature, commandes idempotentes et reconnexion. Sans
// dépendance à React ni au navigateur : transport, horloge et stockage de
// l'identité sont fournis par l'appelant, ce qui permet de l'essayer sous Node.
//
// Règles centrales :
//  - une commande n'est rapportée réussie qu'à réception de « applied » ;
//    « accepted » signifie seulement « reçue, en file » ;
//  - une commande dont le résultat s'est perdu est renvoyée avec la même clé
//    d'idempotence : le poste ne l'applique jamais deux fois ;
//  - aucun secret durable n'existe : l'appareil signe un défi neuf à chaque
//    connexion avec une clé privée qu'il ne peut pas exporter.

import type { IdentityStore } from './identity.ts';
import {
  PROTOCOL_NAME,
  PROTOCOL_VERSION,
  authProofMessage,
  pairProofMessage,
  parseServerMessage,
  type CommandArgs,
  type CommandName,
  type LiveState,
  type Role,
  type ServerError,
  type ServerMessage,
} from './protocol.ts';

export type Phase =
  | 'connecting' // ouverture de la liaison, ou preuve d'identité en cours
  | 'unpaired' // relié au poste, pas encore jumelé
  | 'pairing' // demande envoyée, réponse attendue
  | 'awaiting-approval' // secret ou code accepté : l'opérateur doit approuver sur le poste
  | 'ready' // autorisé : les commandes sont possibles
  | 'offline' // liaison perdue, nouvel essai programmé
  | 'incompatible' // le poste parle une autre version du protocole
  | 'unsupported' // ce navigateur ne peut pas créer de clé d'appareil (page non sécurisée)
  | 'stopped';

export type NoticeCode =
  | 'pairing_failed'
  | 'rate_limited'
  | 'invalid_key'
  | 'pairing_refused'
  | 'pairing_expired'
  | 'session_ended'
  | 'revoked'
  | 'key_revoked'
  | 'clock_skew'
  | 'other_station'
  | 'incompatible'
  | 'unsupported';

export interface Notice {
  code: NoticeCode;
  // Message du poste, s'il en a donné un.
  detail: string;
}

// Issue d'une commande, telle qu'elle peut être affichée.
//  applied     : confirmée par le poste après application ;
//  rejected    : refusée par le poste (capacité, état changé, fin de déroulé…) ;
//  failed      : erreur du poste, ou accès retiré entre-temps ;
//  expired     : trop ancienne, le poste ne l'a pas appliquée ;
//  unconfirmed : pas de réponse dans le délai — son sort est inconnu ;
//  offline     : non envoyée, la liaison n'était pas établie.
export type OutcomeStatus = 'applied' | 'rejected' | 'failed' | 'expired' | 'unconfirmed' | 'offline';

export interface CommandOutcome {
  name: CommandName;
  ok: boolean; // vrai uniquement pour « applied »
  status: OutcomeStatus;
  code: string;
  message: string;
  at: number;
}

export interface ConnectionSnapshot {
  phase: Phase;
  station: string;
  secure: boolean;
  role: Role | null;
  scopes: readonly string[];
  state: LiveState | null;
  revision: number;
  notice: Notice | null;
  pending: readonly CommandName[];
  lastOutcome: CommandOutcome | null;
}

// La liaison elle-même est fournie par l'appelant : WebSocket du navigateur
// ou de Node (voir webSocketTransport), ou doublure dans les essais. Le
// protocole de commandes ne dépend pas d'elle.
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

export interface ConnectionOptions {
  url: string;
  createTransport: TransportFactory;
  identity: IdentityStore;
  clock?: Clock;
  newId?: () => string;
  commandTimeoutMs?: number;
  pingIntervalMs?: number;
  silenceLimitMs?: number;
}

export interface PairingDetails {
  name: string;
  platform: string;
}

const systemClock: Clock = {
  now: () => Date.now(),
  setTimeout: (callback, delayMs) => setTimeout(callback, delayMs),
  clearTimeout: (handle) => clearTimeout(handle as ReturnType<typeof setTimeout>),
};

const RETRY_DELAYS_MS = [500, 1000, 2000, 4000, 5000];
const SLOW_RETRY_MS = 60_000;

interface PendingCommand {
  name: CommandName;
  args: CommandArgs;
  commandId: string;
  createdAt: number;
  expectedRevision: number | null;
  resolve: (outcome: CommandOutcome) => void;
  timer: unknown;
}

interface HelloInfo {
  installationId: string;
  connectionId: string;
  nonce: string;
}

export class RemoteConnection {
  private readonly options: ConnectionOptions;
  private readonly clock: Clock;
  private readonly commandTimeoutMs: number;
  private readonly pingIntervalMs: number;
  private readonly silenceLimitMs: number;
  private readonly listeners = new Set<() => void>();
  // Ordre d'insertion conservé : les commandes en attente sont renvoyées dans l'ordre.
  private readonly pendingCommands = new Map<string, PendingCommand>();

  private socket: Transport | null = null;
  // Incrémenté à chaque ouverture ou abandon de liaison : les événements
  // d'une liaison abandonnée sont reconnus et ignorés.
  private generation = 0;
  private hello: HelloInfo | null = null;
  private sequence = 0;
  private snapshot: ConnectionSnapshot = {
    phase: 'stopped',
    station: '',
    secure: false,
    role: null,
    scopes: [],
    state: null,
    revision: 0,
    notice: null,
    pending: [],
    lastOutcome: null,
  };
  private retryCount = 0;
  private retryOverrideMs: number | null = null;
  private retryTimer: unknown = null;
  private pingTimer: unknown = null;
  private lastMessageAt = 0;

  constructor(options: ConnectionOptions) {
    this.options = options;
    this.clock = options.clock ?? systemClock;
    this.commandTimeoutMs = options.commandTimeoutMs ?? 6000;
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
    if (!this.options.identity.isAvailable()) {
      // Sans clé d'appareil, pas de liaison : jamais de mode dégradé.
      this.update({ phase: 'unsupported', notice: { code: 'unsupported', detail: '' } });
      return;
    }
    this.retryCount = 0;
    this.open();
  }

  stop(): void {
    this.cancelRetry();
    this.failPending('failed', 'connection_lost');
    this.dropSocket();
    this.update({ phase: 'stopped', role: null, scopes: [] });
  }

  private open(): void {
    this.cancelRetry();
    this.hello = null;
    this.sequence = 0;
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
    this.hello = null;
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

  private reopen(): void {
    this.dropSocket();
    this.retryCount = 0;
    this.open();
  }

  private onConnectionLost(): void {
    this.hello = null;
    if (this.pingTimer !== null) {
      this.clock.clearTimeout(this.pingTimer);
      this.pingTimer = null;
    }
    if (this.snapshot.phase === 'stopped' || this.snapshot.phase === 'incompatible') return;
    // Les commandes en attente ne sont pas déclarées perdues : elles seront
    // renvoyées, avec la même clé d'idempotence, si la liaison revient à temps.
    this.scheduleRetry();
  }

  private scheduleRetry(): void {
    const delay = this.retryOverrideMs ?? RETRY_DELAYS_MS[Math.min(this.retryCount, RETRY_DELAYS_MS.length - 1)] ?? 5000;
    this.retryOverrideMs = null;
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
      if (this.hello !== null) this.transmit({ type: 'ping' });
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
        if (message.protocol !== PROTOCOL_NAME || message.protocolVersion !== PROTOCOL_VERSION) {
          this.becomeIncompatible(`${message.protocol} v${message.protocolVersion}`, message.station);
          return;
        }
        this.hello = { installationId: message.installationId, connectionId: message.connectionId, nonce: message.nonce };
        this.retryCount = 0;
        this.update({ station: message.station, secure: message.secure });
        void this.proveIdentity(this.generation);
        return;
      }

      case 'pair.pending':
        this.update({ phase: 'awaiting-approval', notice: null });
        return;

      case 'pair.approved': {
        const installationId = this.hello?.installationId ?? '';
        const generation = this.generation;
        void this.options.identity.remember(installationId, message.deviceId).then(() => {
          if (this.generation !== generation) return;
          this.update({ phase: 'ready', role: message.role, scopes: message.scopes, notice: null });
        });
        return;
      }

      case 'auth.ok':
        this.update({ phase: 'ready', role: message.role, scopes: message.scopes, notice: null });
        // Commandes restées sans réponse avant la coupure : mêmes clés, le poste ne rejoue rien.
        for (const pending of this.pendingCommands.values()) this.transmitCommand(pending);
        return;

      case 'session.updated':
        this.update({ role: message.role, scopes: message.scopes });
        return;

      case 'state.snapshot':
        this.update({ state: message.state, revision: message.revision });
        return;

      case 'state.changed':
        // Ordre garanti par la révision : un état plus ancien n'écrase jamais un plus récent.
        if (message.revision > this.snapshot.revision) this.update({ state: message.state, revision: message.revision });
        return;

      case 'command.result': {
        if (!this.pendingCommands.has(message.commandId)) return; // réponse tardive : déjà rapportée
        if (message.status === 'accepted') return; // en file sur le poste : pas encore un résultat
        if (message.status === 'applied') {
          this.settle(message.commandId, 'applied', '', '');
        } else {
          this.settle(message.commandId, message.status, message.error?.code ?? message.status, message.error?.message ?? '');
        }
        return;
      }

      case 'error':
        this.handleError(message.error);
        return;

      case 'revoked':
        // L'opérateur a retiré cet appareil : la clé ne vaut plus rien.
        this.forgetIdentity({ code: 'revoked', detail: '' }, 'revoked');
        return;

      case 'pong':
        return;
    }
  }

  private becomeIncompatible(detail: string, station = this.snapshot.station): void {
    this.failPending('failed', 'connection_lost');
    this.update({ phase: 'incompatible', station, notice: { code: 'incompatible', detail } });
    this.dropSocket();
  }

  // Après le salut : si l'appareil est jumelé à CE poste, il signe le défi ;
  // sinon il attend un QR code ou un code de secours.
  private async proveIdentity(generation: number): Promise<void> {
    const hello = this.hello;
    if (hello === null) return;
    let identity;
    try {
      identity = await this.options.identity.load();
    } catch {
      identity = null;
    }
    if (this.generation !== generation) return;

    if (identity === null || identity.deviceId === null) {
      this.failPending('failed', 'connection_lost');
      this.update({ phase: 'unpaired', role: null, scopes: [] });
      return;
    }
    if (identity.installationId !== hello.installationId) {
      // Un autre poste répond à cette adresse : le jumelage enregistré ne le concerne pas.
      this.failPending('failed', 'connection_lost');
      this.update({ phase: 'unpaired', role: null, scopes: [], state: null, notice: { code: 'other_station', detail: '' } });
      return;
    }

    const timestamp = new Date(this.clock.now()).toISOString();
    let signature: string;
    try {
      signature = await identity.sign(
        authProofMessage(hello.installationId, identity.deviceId, hello.connectionId, hello.nonce, timestamp),
      );
    } catch {
      return;
    }
    if (this.generation !== generation) return;
    this.transmit({ type: 'auth', device_id: identity.deviceId, timestamp, signature });
  }

  private handleError(error: ServerError): void {
    switch (error.code) {
      case 'pairing_failed':
      case 'invalid_key':
        this.update({ phase: 'unpaired', notice: { code: error.code, detail: error.message } });
        return;
      case 'pairing_refused':
      case 'pairing_expired':
        // Le poste ferme ensuite la liaison ; la reconnexion ramène à l'écran de jumelage.
        this.update({ phase: 'unpaired', notice: { code: error.code, detail: error.message } });
        return;
      case 'rate_limited':
        // Trop d'essais : on n'insiste pas, le prochain essai attendra.
        this.retryOverrideMs = SLOW_RETRY_MS;
        this.update({ notice: { code: 'rate_limited', detail: error.message } });
        return;
      case 'already_registered': {
        // Le poste connaît déjà cette clé : on retient l'identifiant qu'il indique et on se présente.
        const installationId = this.hello?.installationId ?? '';
        if (error.deviceId === '' || installationId === '') {
          this.update({ phase: 'unpaired', notice: { code: 'pairing_failed', detail: error.message } });
          return;
        }
        void this.options.identity.remember(installationId, error.deviceId).then(() => this.reopen());
        return;
      }
      case 'key_revoked':
        this.forgetIdentity({ code: 'key_revoked', detail: error.message }, 'revoked');
        return;
      case 'device_revoked':
        this.forgetIdentity({ code: 'revoked', detail: error.message }, 'revoked');
        return;
      case 'auth_failed':
        // Appareil inconnu de ce poste (base du poste réinitialisée, par exemple).
        this.forgetIdentity({ code: 'session_ended', detail: error.message }, 'connection_lost');
        return;
      case 'nonce_expired':
        this.reopen(); // un défi neuf suffit
        return;
      case 'clock_skew':
        this.retryOverrideMs = SLOW_RETRY_MS;
        this.update({ notice: { code: 'clock_skew', detail: error.message } });
        return;
      case 'unsupported_version':
        this.becomeIncompatible(error.message);
        return;
      default:
        return;
    }
  }

  // Oublie le jumelage (et détruit la clé), puis repart d'une liaison neuve.
  private forgetIdentity(notice: Notice | null, pendingCode: string): void {
    this.failPending('failed', pendingCode);
    this.dropSocket();
    this.update({ phase: 'connecting', role: null, scopes: [], state: null, revision: 0, notice });
    const generation = this.generation;
    void this.options.identity
      .clear()
      .catch(() => undefined)
      .then(() => {
        if (this.generation !== generation || this.snapshot.phase === 'stopped') return;
        this.retryCount = 0;
        this.open();
      });
  }

  // --- Jumelage ----------------------------------------------------------------------------------

  // Voie normale : identifiant et secret portés par le QR code du poste.
  pairWithSecret(pairingId: string, secret: string, details: PairingDetails): Promise<boolean> {
    return this.pair({ pairing_id: pairingId, secret }, details);
  }

  // Voie de secours : code court affiché sur le poste.
  pairWithCode(code: string, details: PairingDetails): Promise<boolean> {
    return this.pair({ code }, details);
  }

  private async pair(proof: Record<string, string>, details: PairingDetails): Promise<boolean> {
    const hello = this.hello;
    if (this.snapshot.phase !== 'unpaired' || hello === null) return false;
    const generation = this.generation;
    this.update({ phase: 'pairing', notice: null });

    try {
      let identity = await this.options.identity.load();
      // Jamais la même clé pour deux postes, ni une clé déjà associée à un ancien jumelage.
      if (identity === null || identity.deviceId !== null) {
        await this.options.identity.clear();
        identity = await this.options.identity.create();
      }
      const signature = await identity.sign(
        pairProofMessage(hello.installationId, hello.connectionId, hello.nonce, identity.publicKey),
      );
      if (this.generation !== generation) return false;
      const sent = this.transmit({
        type: 'pair.request',
        ...proof,
        name: details.name,
        platform: details.platform,
        public_key: identity.publicKey,
        signature,
      });
      if (!sent) this.update({ phase: 'unpaired' });
      return sent;
    } catch {
      if (this.generation === generation) this.update({ phase: 'unpaired', notice: { code: 'unsupported', detail: '' } });
      return false;
    }
  }

  // Abandonne une demande de jumelage en attente et repart d'une liaison neuve.
  cancelPairing(): void {
    if (this.snapshot.phase !== 'pairing' && this.snapshot.phase !== 'awaiting-approval') return;
    this.update({ notice: null });
    this.reopen();
  }

  // Oublie le jumelage de cet appareil et détruit sa clé : il faudra le jumeler de nouveau.
  // Sur le poste, l'appareil reste listé jusqu'à ce que l'opérateur le révoque.
  forget(): void {
    if (this.snapshot.phase === 'stopped') {
      void this.options.identity.clear().catch(() => undefined);
      return;
    }
    this.update({ lastOutcome: null });
    this.forgetIdentity(null, 'connection_lost');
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
      const outcome = this.outcome(name, 'offline', 'offline', '');
      this.update({ lastOutcome: outcome });
      return Promise.resolve(outcome);
    }

    const commandId = (this.options.newId ?? defaultId)();
    return new Promise<CommandOutcome>((resolve) => {
      const pending: PendingCommand = {
        name,
        args,
        commandId,
        createdAt: this.clock.now(),
        // La commande vaut pour l'état que l'opérateur avait sous les yeux.
        expectedRevision: name === 'state.get' ? null : this.snapshot.revision,
        resolve,
        // Passé ce délai sans confirmation, son sort est annoncé comme inconnu, jamais comme réussi.
        timer: this.clock.setTimeout(() => this.settle(commandId, 'unconfirmed', 'timeout', ''), this.commandTimeoutMs),
      };
      this.pendingCommands.set(commandId, pending);
      this.update({ pending: this.pendingNames() });
      this.transmitCommand(pending);
    });
  }

  private transmitCommand(pending: PendingCommand): void {
    this.sequence += 1;
    const message: Record<string, unknown> = {
      type: 'command',
      protocol_version: PROTOCOL_VERSION,
      command_id: pending.commandId,
      // Même clé à chaque renvoi : le poste reconnaît la répétition et ne rejoue rien.
      idempotency_key: pending.commandId,
      sequence: this.sequence,
      command: pending.name,
      arguments: pending.args,
      // Âge mesuré sur l'horloge de cet appareil seulement : pas de comparaison d'horloges.
      age_ms: this.clock.now() - pending.createdAt,
    };
    if (pending.expectedRevision !== null) message.expected_state_revision = pending.expectedRevision;
    this.transmit(message);
  }

  private outcome(name: CommandName, status: OutcomeStatus, code: string, message: string): CommandOutcome {
    const ok = status === 'applied';
    return { name, ok, status, code: ok ? '' : code, message: ok ? '' : message, at: this.clock.now() };
  }

  private pendingNames(): CommandName[] {
    return [...this.pendingCommands.values()].map((pending) => pending.name);
  }

  private settle(commandId: string, status: OutcomeStatus, code: string, message: string): void {
    const pending = this.pendingCommands.get(commandId);
    if (pending === undefined) return;
    this.pendingCommands.delete(commandId);
    this.clock.clearTimeout(pending.timer);
    const outcome = this.outcome(pending.name, status, code, message);
    this.update({ pending: this.pendingNames(), lastOutcome: outcome });
    pending.resolve(outcome);
  }

  private failPending(status: OutcomeStatus, code: string): void {
    for (const commandId of [...this.pendingCommands.keys()]) this.settle(commandId, status, code, '');
  }
}

function defaultId(): string {
  if (typeof crypto.randomUUID === 'function') return crypto.randomUUID();
  const bytes = crypto.getRandomValues(new Uint8Array(16));
  return [...bytes].map((byte) => byte.toString(16).padStart(2, '0')).join('');
}
