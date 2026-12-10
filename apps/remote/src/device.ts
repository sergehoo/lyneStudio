// Ce qui dépend du navigateur : clé d'appareil gardée dans IndexedDB, nom de
// l'appareil, jumelage porté par le QR code, adresse du poste de régie.

import {
  generateStoredIdentity,
  identityFromStored,
  webCryptoAvailable,
  type DeviceIdentity,
  type IdentityStore,
  type StoredIdentity,
} from './identity.ts';
import { DEFAULT_CONTROL_PORT } from './protocol.ts';
import { t } from './i18n.ts';

// --- Identité de l'appareil ------------------------------------------------------
// La paire de clés est rangée dans IndexedDB, qui sait conserver un objet
// CryptoKey sans jamais exposer la valeur de la clé privée (non exportable).
// Rien de sensible ne va dans localStorage.

const DATABASE = 'lyne-remote';
const STORE = 'identity';
const RECORD = 'device';

function openDatabase(): Promise<IDBDatabase> {
  return new Promise((resolve, reject) => {
    const request = window.indexedDB.open(DATABASE, 1);
    request.onupgradeneeded = () => request.result.createObjectStore(STORE);
    request.onsuccess = () => resolve(request.result);
    request.onerror = () => reject(request.error ?? new Error('IndexedDB indisponible'));
  });
}

async function transact<T>(mode: IDBTransactionMode, run: (store: IDBObjectStore) => IDBRequest<T>): Promise<T> {
  const database = await openDatabase();
  try {
    return await new Promise<T>((resolve, reject) => {
      const transaction = database.transaction(STORE, mode);
      const request = run(transaction.objectStore(STORE));
      transaction.oncomplete = () => resolve(request.result);
      transaction.onerror = () => reject(transaction.error ?? new Error('IndexedDB : écriture refusée'));
      transaction.onabort = () => reject(transaction.error ?? new Error('IndexedDB : opération annulée'));
    });
  } finally {
    database.close();
  }
}

function isStoredIdentity(value: unknown): value is StoredIdentity {
  if (typeof value !== 'object' || value === null) return false;
  const candidate = value as Partial<StoredIdentity>;
  return typeof candidate.publicKey === 'string' && typeof candidate.keyPair === 'object' && candidate.keyPair !== null;
}

export const browserIdentity: IdentityStore = {
  // WebCrypto n'existe que sur une page sécurisée (HTTPS, ou le poste lui-même).
  isAvailable: () => window.isSecureContext && webCryptoAvailable() && typeof window.indexedDB !== 'undefined',

  async load(): Promise<DeviceIdentity | null> {
    const stored = await transact<unknown>('readonly', (store) => store.get(RECORD));
    return isStoredIdentity(stored) ? identityFromStored(stored) : null;
  },

  async create(): Promise<DeviceIdentity> {
    const stored = await generateStoredIdentity();
    await transact('readwrite', (store) => store.put(stored, RECORD));
    return identityFromStored(stored);
  },

  async remember(installationId: string, deviceId: string): Promise<void> {
    const stored = await transact<unknown>('readonly', (store) => store.get(RECORD));
    if (!isStoredIdentity(stored)) return;
    await transact('readwrite', (store) => store.put({ ...stored, installationId, deviceId }, RECORD));
  },

  async clear(): Promise<void> {
    await transact('readwrite', (store) => store.delete(RECORD));
  },
};

// --- Nom et type de l'appareil (rien de secret) -------------------------------------

const NAME_KEY = 'lyne-remote.device-name';

function readItem(key: string): string | null {
  try {
    return window.localStorage.getItem(key);
  } catch {
    return null; // navigation privée ou stockage refusé
  }
}

function writeItem(key: string, value: string): void {
  try {
    window.localStorage.setItem(key, value);
  } catch {
    // sans gravité : le nom sera redemandé
  }
}

export function guessPlatform(userAgent: string): string {
  if (/iPhone/i.test(userAgent)) return 'iPhone';
  if (/iPad/i.test(userAgent)) return 'iPad';
  if (/Android/i.test(userAgent)) return /Mobile/i.test(userAgent) ? t('device.phone') + ' Android' : t('device.tablet') + ' Android';
  if (/Macintosh|Mac OS X/i.test(userAgent)) return 'Mac';
  if (/Windows/i.test(userAgent)) return 'PC Windows';
  return t('device.computer');
}

export function loadDeviceName(): string {
  const saved = readItem(NAME_KEY);
  return saved !== null && saved.trim() !== '' ? saved : guessPlatform(window.navigator.userAgent);
}

export function saveDeviceName(name: string): void {
  writeItem(NAME_KEY, name.trim());
}

// --- Jumelage porté par le QR code ----------------------------------------------------
// Le QR code du poste mène à « …/#v=2&i=<poste>&p=<jumelage>&s=<secret> ». Le
// fragment n'est jamais envoyé à un serveur. Il est lu une fois puis retiré de
// l'adresse : le secret ne sert qu'une fois et ne doit rester ni dans
// l'historique ni dans une adresse copiée.

export interface ScannedPairing {
  version: number;
  installationId: string;
  pairingId: string;
  secret: string;
}

export function parsePairingFragment(hash: string): ScannedPairing | null {
  if (!hash.startsWith('#')) return null;
  const params = new URLSearchParams(hash.slice(1));
  const version = Number(params.get('v'));
  const installationId = params.get('i') ?? '';
  const pairingId = params.get('p') ?? '';
  const secret = params.get('s') ?? '';
  const safe = /^[A-Za-z0-9_-]{8,128}$/;
  if (!Number.isInteger(version) || !safe.test(installationId) || !safe.test(pairingId) || !safe.test(secret)) return null;
  return { version, installationId, pairingId, secret };
}

export function takeScannedPairing(): ScannedPairing | null {
  const scanned = parsePairingFragment(window.location.hash);
  if (window.location.hash !== '') {
    try {
      window.history.replaceState(null, '', window.location.pathname + window.location.search);
    } catch {
      // sans gravité
    }
  }
  return scanned;
}

// --- Adresse du serveur de contrôle ------------------------------------------------------
// La page est servie par le poste, qui indique dans config.json le port de son
// serveur de contrôle. Une page HTTPS ne joint le poste qu'en WSS : il n'y a
// pas de repli vers une liaison en clair.
export async function resolveControlUrl(): Promise<string> {
  let port = DEFAULT_CONTROL_PORT;
  let secure = window.location.protocol === 'https:';
  try {
    const controller = new AbortController();
    const timer = window.setTimeout(() => controller.abort(), 3000);
    const response = await fetch('./config.json', { cache: 'no-store', signal: controller.signal });
    window.clearTimeout(timer);
    if (response.ok) {
      const config: unknown = await response.json();
      if (typeof config === 'object' && config !== null) {
        const { ws_port: wsPort, secure: announced } = config as { ws_port?: unknown; secure?: unknown };
        if (typeof wsPort === 'number' && Number.isInteger(wsPort) && wsPort > 0 && wsPort < 65536) port = wsPort;
        if (announced === true) secure = true;
      }
    }
  } catch {
    // config.json absent ou illisible (serveur de développement) : port par défaut
  }
  return `${secure ? 'wss' : 'ws'}://${window.location.hostname}:${port}`;
}
