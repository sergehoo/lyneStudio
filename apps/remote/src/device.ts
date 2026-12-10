// Ce qui dépend du navigateur : mémoire locale, nom de l'appareil, code de
// jumelage porté par le QR code, adresse du poste de régie.

import type { TokenStore } from './connection.ts';
import { DEFAULT_CONTROL_PORT } from './protocol.ts';
import { t } from './i18n.ts';

const TOKEN_KEY = 'lyne-remote.token';
const NAME_KEY = 'lyne-remote.device-name';

function readItem(key: string): string | null {
  try {
    return window.localStorage.getItem(key);
  } catch {
    return null; // navigation privée ou stockage refusé
  }
}

function writeItem(key: string, value: string | null): void {
  try {
    if (value === null) window.localStorage.removeItem(key);
    else window.localStorage.setItem(key, value);
  } catch {
    // Sans stockage, l'appareil devra simplement être jumelé à chaque visite.
  }
}

// Le jeton de session reste sur cet appareil ; le poste peut le révoquer.
export const browserTokens: TokenStore = {
  load: () => readItem(TOKEN_KEY),
  save: (token) => writeItem(TOKEN_KEY, token),
  clear: () => writeItem(TOKEN_KEY, null),
};

export function guessDeviceName(userAgent: string): string {
  if (/iPhone/i.test(userAgent)) return 'iPhone';
  if (/iPad/i.test(userAgent)) return 'iPad';
  if (/Android/i.test(userAgent)) return /Mobile/i.test(userAgent) ? t('device.phone') + ' Android' : t('device.tablet') + ' Android';
  if (/Macintosh|Mac OS X/i.test(userAgent)) return 'Mac';
  if (/Windows/i.test(userAgent)) return 'PC Windows';
  return t('device.computer');
}

export function loadDeviceName(): string {
  const saved = readItem(NAME_KEY);
  return saved !== null && saved.trim() !== '' ? saved : guessDeviceName(window.navigator.userAgent);
}

export function saveDeviceName(name: string): void {
  writeItem(NAME_KEY, name.trim());
}

// Le QR code du poste mène à « …/#c=123456 ». Le code est lu une fois puis
// retiré de l'adresse : il ne sert qu'une fois et ne doit pas rester dans
// l'historique ni être réutilisé au rechargement.
export function takePairingCodeFromAddress(): string | null {
  const match = /^#c=(\d{6})$/.exec(window.location.hash);
  if (window.location.hash !== '') {
    try {
      window.history.replaceState(null, '', window.location.pathname + window.location.search);
    } catch {
      // sans gravité
    }
  }
  return match?.[1] ?? null;
}

// La page est servie par le poste : il indique dans config.json le port de
// son serveur de contrôle. À défaut (développement), le port habituel.
export async function resolveControlUrl(): Promise<string> {
  let port = DEFAULT_CONTROL_PORT;
  try {
    const controller = new AbortController();
    const timer = window.setTimeout(() => controller.abort(), 3000);
    const response = await fetch('./config.json', { cache: 'no-store', signal: controller.signal });
    window.clearTimeout(timer);
    if (response.ok) {
      const config: unknown = await response.json();
      if (typeof config === 'object' && config !== null && 'wsPort' in config) {
        const value = (config as { wsPort: unknown }).wsPort;
        if (typeof value === 'number' && Number.isInteger(value) && value > 0 && value < 65536) port = value;
      }
    }
  } catch {
    // config.json absent ou illisible : port par défaut
  }
  return `ws://${window.location.hostname}:${port}`;
}
