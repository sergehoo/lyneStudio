// Protocole de contrôle local de Lyne Studio, version 2, côté télécommande.
// Référence : docs/protocole-controle-local.md.

export const PROTOCOL_NAME = 'lyne-control';
export const PROTOCOL_VERSION = 2;
export const DEFAULT_CONTROL_PORT = 48620;

export type Role = 'operator' | 'assistant' | 'viewer';

export type Scope =
  | 'state.read'
  | 'show.read'
  | 'outputs.read'
  | 'show.navigate'
  | 'show.jump'
  | 'output.black'
  | 'output.safety'
  | 'output.clear'
  | 'media.control';

export type CommandName =
  | 'state.get'
  | 'show.start'
  | 'show.next'
  | 'show.previous'
  | 'show.goto'
  | 'output.black'
  | 'output.safety'
  | 'output.clear_text'
  | 'output.clear_media'
  | 'output.clear_all'
  | 'media.play'
  | 'media.pause'
  | 'media.stop';

export type CommandArgs = Record<string, string | number | boolean>;

// Capacité exigée par chaque commande. Le poste de régie reste seul juge : ce
// tableau ne sert qu'à ne pas proposer ce qu'il refuserait.
const REQUIRED_SCOPE: Record<CommandName, Scope> = {
  'state.get': 'state.read',
  'show.next': 'show.navigate',
  'show.previous': 'show.navigate',
  'show.goto': 'show.jump',
  'show.start': 'show.jump',
  'output.black': 'output.black',
  'output.safety': 'output.safety',
  'output.clear_text': 'output.clear',
  'output.clear_media': 'output.clear',
  'output.clear_all': 'output.clear',
  'media.play': 'media.control',
  'media.pause': 'media.control',
  'media.stop': 'media.control',
};

export function requiredScope(command: CommandName): Scope {
  return REQUIRED_SCOPE[command];
}

export function allows(scopes: readonly string[], command: CommandName): boolean {
  return scopes.includes(REQUIRED_SCOPE[command]);
}

// --- Messages à signer -----------------------------------------------------------
// Ils lient la signature à ce poste, à cette connexion et à ce défi.

export function pairProofMessage(installationId: string, connectionId: string, nonce: string, publicKey: string): string {
  return `lyne-pair-v2\n${installationId}\n${connectionId}\n${nonce}\n${publicKey}`;
}

export function authProofMessage(
  installationId: string,
  deviceId: string,
  connectionId: string,
  nonce: string,
  timestamp: string,
): string {
  return `lyne-auth-v2\n${installationId}\n${deviceId}\n${connectionId}\n${nonce}\n${timestamp}`;
}

// --- État du direct ---------------------------------------------------------------

export interface RundownEntry {
  title: string;
  kind: string;
  slideCount: number;
  hidden: boolean;
}

export interface MediaState {
  loaded: boolean;
  state: string;
  name: string;
}

// État publié par le poste. Selon les capacités de lecture de l'appareil, le
// déroulé, le texte et l'état des sorties peuvent être absents : ils prennent
// alors leur valeur neutre.
// Ce que le poste dit du programme. « live » : la sortie de la salle affiche réellement la diapositive ;
// « program » : elle est au programme mais la salle ne la voit pas (sortie fermée, en cours d'ouverture ou
// écran déconnecté). La télécommande n'écrit « EN DIRECT » que sur « live ».
export type ProgramState = 'none' | 'rehearsal' | 'program' | 'live';
// État de la sortie de la salle ; « unknown » quand cet appareil n'a pas le droit de le lire.
export type RoomState = 'closed' | 'opening' | 'showing' | 'lost' | 'unknown';

export interface LiveState {
  serviceOpen: boolean;
  serviceName: string;
  serviceStatus: string;
  // Une diapositive est au programme (envoyée par la régie) — ce qui ne dit pas que la salle la voit.
  onAir: boolean;
  programState: ProgramState;
  room: RoomState;
  roomScreen: string;
  stream: string;
  rehearsal: boolean;
  itemIndex: number;
  slideIndex: number;
  itemTitle: string;
  slideLabel: string;
  slideText: string;
  nextLabel: string;
  hasNext: boolean;
  hasPrevious: boolean;
  black: boolean;
  safety: boolean;
  textCleared: boolean;
  mediaCleared: boolean;
  rundown: RundownEntry[];
  media: MediaState;
}

export interface ServerError {
  code: string;
  message: string;
  deviceId: string;
}

export type CommandStatus = 'accepted' | 'applied' | 'rejected' | 'failed' | 'expired';

export type ServerMessage =
  | {
      type: 'hello';
      protocol: string;
      protocolVersion: number;
      installationId: string;
      station: string;
      connectionId: string;
      nonce: string;
      secure: boolean;
    }
  | { type: 'pair.pending'; pairingId: string }
  | { type: 'pair.approved' | 'auth.ok'; deviceId: string; sessionId: string; role: Role; scopes: string[] }
  | { type: 'session.updated'; role: Role; scopes: string[] }
  | { type: 'state.snapshot' | 'state.changed'; revision: number; state: LiveState }
  | {
      type: 'command.result';
      commandId: string;
      status: CommandStatus;
      appliedRevision: number | null;
      currentRevision: number | null;
      duplicate: boolean;
      error: ServerError | null;
    }
  | { type: 'error'; error: ServerError }
  | { type: 'revoked' }
  | { type: 'pong' };

// --- Lecture prudente des messages : tout ce qui vient du réseau est vérifié ---

type Json = Record<string, unknown>;

function isObject(value: unknown): value is Json {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function text(value: unknown, fallback = ''): string {
  return typeof value === 'string' ? value : fallback;
}

function flag(value: unknown): boolean {
  return value === true;
}

function integer(value: unknown, fallback: number): number {
  return typeof value === 'number' && Number.isFinite(value) ? Math.trunc(value) : fallback;
}

// Un poste plus ancien, ou une valeur inconnue : on ne prétend jamais « en direct » sans que le poste l'ait dit.
function parseProgramState(value: unknown, onAir: boolean, rehearsal: boolean): ProgramState {
  if (value === 'none' || value === 'rehearsal' || value === 'program' || value === 'live') return value;
  return rehearsal ? 'rehearsal' : onAir ? 'program' : 'none';
}

function parseRoomState(value: unknown): RoomState {
  return value === 'closed' || value === 'opening' || value === 'showing' || value === 'lost' ? value : 'unknown';
}

function parseRole(value: unknown): Role | null {
  return value === 'operator' || value === 'assistant' || value === 'viewer' ? value : null;
}

function parseScopes(value: unknown): string[] {
  return Array.isArray(value) ? value.filter((scope): scope is string => typeof scope === 'string') : [];
}

function parseStatus(value: unknown): CommandStatus | null {
  return value === 'accepted' || value === 'applied' || value === 'rejected' || value === 'failed' || value === 'expired'
    ? value
    : null;
}

export function parseLiveState(value: unknown): LiveState | null {
  if (!isObject(value)) return null;
  const rundown: RundownEntry[] = [];
  if (Array.isArray(value.rundown)) {
    for (const entry of value.rundown) {
      if (!isObject(entry)) continue;
      rundown.push({
        title: text(entry.title),
        kind: text(entry.kind),
        slideCount: Math.max(0, integer(entry.slide_count, 0)),
        hidden: flag(entry.hidden),
      });
    }
  }
  const media = isObject(value.media) ? value.media : {};
  return {
    serviceOpen: flag(value.service_open),
    serviceName: text(value.service_name),
    serviceStatus: text(value.service_status),
    onAir: flag(value.on_air),
    programState: parseProgramState(value.program_state, flag(value.on_air), flag(value.rehearsal)),
    room: parseRoomState(value.room),
    roomScreen: text(value.room_screen),
    stream: text(value.stream, 'unknown'),
    rehearsal: flag(value.rehearsal),
    itemIndex: integer(value.item_index, -1),
    slideIndex: integer(value.slide_index, -1),
    itemTitle: text(value.item_title),
    slideLabel: text(value.slide_label),
    slideText: text(value.slide_text),
    nextLabel: text(value.next_label),
    hasNext: flag(value.has_next),
    hasPrevious: flag(value.has_previous),
    black: flag(value.black),
    safety: flag(value.safety),
    textCleared: flag(value.text_cleared),
    mediaCleared: flag(value.media_cleared),
    rundown,
    media: { loaded: flag(media.loaded), state: text(media.state, 'stopped'), name: text(media.name) },
  };
}

function parseError(value: unknown): ServerError | null {
  if (!isObject(value)) return null;
  return { code: text(value.code, 'unknown'), message: text(value.message), deviceId: text(value.device_id) };
}

function revisionOrNull(value: unknown): number | null {
  return typeof value === 'number' && Number.isFinite(value) ? Math.trunc(value) : null;
}

// Renvoie null pour tout message illisible ou inconnu : il est alors ignoré.
export function parseServerMessage(raw: string): ServerMessage | null {
  let value: unknown;
  try {
    value = JSON.parse(raw);
  } catch {
    return null;
  }
  if (!isObject(value)) return null;

  switch (value.type) {
    case 'hello':
      return {
        type: 'hello',
        protocol: text(value.protocol),
        protocolVersion: integer(value.protocol_version, -1),
        installationId: text(value.installation_id),
        station: text(value.station),
        connectionId: text(value.connection_id),
        nonce: text(value.nonce),
        secure: flag(value.secure),
      };
    case 'pair.pending':
      return { type: 'pair.pending', pairingId: text(value.pairing_id) };
    case 'pair.approved':
    case 'auth.ok': {
      const role = parseRole(value.role);
      const deviceId = text(value.device_id);
      if (role === null || deviceId === '') return null;
      return { type: value.type, deviceId, sessionId: text(value.session_id), role, scopes: parseScopes(value.scopes) };
    }
    case 'session.updated': {
      const role = parseRole(value.role);
      return role === null ? null : { type: 'session.updated', role, scopes: parseScopes(value.scopes) };
    }
    case 'state.snapshot':
    case 'state.changed': {
      const state = parseLiveState(value.state);
      const revision = revisionOrNull(value.state_revision);
      return state === null || revision === null ? null : { type: value.type, revision, state };
    }
    case 'command.result': {
      const commandId = text(value.command_id);
      const status = parseStatus(value.status);
      if (commandId === '' || status === null) return null;
      return {
        type: 'command.result',
        commandId,
        status,
        appliedRevision: revisionOrNull(value.applied_state_revision),
        currentRevision: revisionOrNull(value.current_state_revision),
        duplicate: flag(value.duplicate),
        error: parseError(value.error),
      };
    }
    case 'error': {
      const error = parseError(value.error);
      return error === null ? null : { type: 'error', error };
    }
    case 'revoked':
      return { type: 'revoked' };
    case 'pong':
      return { type: 'pong' };
    default:
      return null;
  }
}
