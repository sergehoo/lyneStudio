// Protocole de contrôle local de Lyne Studio (WebSocket, JSON), côté télécommande.
// Référence : docs/protocole-controle-local.md.

export const PROTOCOL_NAME = 'lyne-control';
export const PROTOCOL_VERSION = 1;
export const DEFAULT_CONTROL_PORT = 48620;

export type Role = 'operator' | 'assistant' | 'viewer';

export type CommandName =
  | 'state.get'
  | 'service.start'
  | 'slide.next'
  | 'slide.previous'
  | 'slide.goto'
  | 'output.black'
  | 'output.safety'
  | 'output.clearText'
  | 'output.clearMedia'
  | 'output.clearAll'
  | 'media.play'
  | 'media.pause'
  | 'media.stop';

export type CommandArgs = Record<string, string | number | boolean>;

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

// État du direct publié par le poste de régie.
export interface LiveState {
  serviceOpen: boolean;
  serviceName: string;
  serviceStatus: string;
  onAir: boolean;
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
}

export type ServerMessage =
  | { type: 'hello'; protocol: string; version: number; station: string; approvalRequired: boolean }
  | { type: 'pairing_pending' }
  | { type: 'paired'; sessionId: string; token: string; role: Role; state: LiveState }
  | { type: 'authenticated'; sessionId: string; role: Role; state: LiveState }
  | { type: 'state'; state: LiveState }
  | { type: 'result'; id: string; ok: boolean; state: LiveState | null; error: ServerError | null }
  | { type: 'error'; error: ServerError }
  | { type: 'revoked' }
  | { type: 'pong' };

// Ce que chaque rôle peut commander. Le poste de régie reste seul juge : ce
// tableau ne sert qu'à griser d'avance les commandes qu'il refuserait.
export function roleAllows(role: Role | null, command: CommandName): boolean {
  if (role === null) return false;
  if (command === 'state.get') return true;
  if (command === 'slide.next' || command === 'slide.previous') return role === 'operator' || role === 'assistant';
  return role === 'operator';
}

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

function parseRole(value: unknown): Role | null {
  return value === 'operator' || value === 'assistant' || value === 'viewer' ? value : null;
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
        slideCount: Math.max(0, integer(entry.slideCount, 0)),
        hidden: flag(entry.hidden),
      });
    }
  }
  const media = isObject(value.media) ? value.media : {};
  return {
    serviceOpen: flag(value.serviceOpen),
    serviceName: text(value.serviceName),
    serviceStatus: text(value.serviceStatus),
    onAir: flag(value.onAir),
    rehearsal: flag(value.rehearsal),
    itemIndex: integer(value.itemIndex, -1),
    slideIndex: integer(value.slideIndex, -1),
    itemTitle: text(value.itemTitle),
    slideLabel: text(value.slideLabel),
    slideText: text(value.slideText),
    nextLabel: text(value.nextLabel),
    hasNext: flag(value.hasNext),
    hasPrevious: flag(value.hasPrevious),
    black: flag(value.black),
    safety: flag(value.safety),
    textCleared: flag(value.textCleared),
    mediaCleared: flag(value.mediaCleared),
    rundown,
    media: { loaded: flag(media.loaded), state: text(media.state, 'stopped'), name: text(media.name) },
  };
}

function parseError(value: unknown): ServerError | null {
  if (!isObject(value)) return null;
  return { code: text(value.code, 'unknown'), message: text(value.message) };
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
        version: integer(value.version, -1),
        station: text(value.station),
        approvalRequired: flag(value.approvalRequired),
      };
    case 'pairing_pending':
      return { type: 'pairing_pending' };
    case 'paired': {
      const role = parseRole(value.role);
      const state = parseLiveState(value.state);
      const token = text(value.token);
      if (role === null || state === null || token === '') return null;
      return { type: 'paired', sessionId: text(value.sessionId), token, role, state };
    }
    case 'authenticated': {
      const role = parseRole(value.role);
      const state = parseLiveState(value.state);
      if (role === null || state === null) return null;
      return { type: 'authenticated', sessionId: text(value.sessionId), role, state };
    }
    case 'state': {
      const state = parseLiveState(value.state);
      return state === null ? null : { type: 'state', state };
    }
    case 'result': {
      const id = typeof value.id === 'string' || typeof value.id === 'number' ? String(value.id) : '';
      if (id === '') return null;
      // Seul un « ok » explicitement vrai vaut succès.
      return { type: 'result', id, ok: value.ok === true, state: parseLiveState(value.state), error: parseError(value.error) };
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
