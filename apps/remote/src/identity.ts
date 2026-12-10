// Identité cryptographique de cet appareil : une paire de clés ECDSA P-256
// créée par WebCrypto. La clé privée est NON EXPORTABLE : même le code de la
// page ne peut pas en lire la valeur, seulement lui demander de signer.
// Le poste de régie ne reçoit et ne garde que la clé publique.

export interface DeviceIdentity {
  // Clé publique : point non compressé X9.63 (65 octets), en base64url.
  publicKey: string;
  // Identifiants reçus au jumelage, ou null tant que l'appareil n'est pas jumelé.
  installationId: string | null;
  deviceId: string | null;
  // Signature ECDSA/SHA-256 du message, r ‖ s en base64url.
  sign(message: string): Promise<string>;
}

// Où l'identité est gardée entre deux visites. Dans le navigateur : IndexedDB
// (voir device.ts) ; dans les essais : la mémoire.
export interface IdentityStore {
  // Faux si la plateforme ne permet pas de créer ou de garder une clé.
  isAvailable(): boolean;
  load(): Promise<DeviceIdentity | null>;
  create(): Promise<DeviceIdentity>;
  remember(installationId: string, deviceId: string): Promise<void>;
  // Oublie le jumelage et détruit la clé.
  clear(): Promise<void>;
}

export interface StoredIdentity {
  keyPair: CryptoKeyPair;
  publicKey: string;
  installationId: string | null;
  deviceId: string | null;
}

export function toBase64Url(bytes: ArrayBuffer | Uint8Array): string {
  const view = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
  let binary = '';
  for (const byte of view) binary += String.fromCharCode(byte);
  return btoa(binary).replaceAll('+', '-').replaceAll('/', '_').replaceAll('=', '');
}

export function fromBase64Url(value: string): Uint8Array<ArrayBuffer> {
  const padded = value.replaceAll('-', '+').replaceAll('_', '/') + '='.repeat((4 - (value.length % 4)) % 4);
  const binary = atob(padded);
  const bytes = new Uint8Array(new ArrayBuffer(binary.length));
  for (let i = 0; i < binary.length; i += 1) bytes[i] = binary.charCodeAt(i);
  return bytes;
}

export function webCryptoAvailable(): boolean {
  return typeof globalThis.crypto !== 'undefined' && typeof globalThis.crypto.subtle !== 'undefined';
}

const ALGORITHM = { name: 'ECDSA', namedCurve: 'P-256' } as const;
const SIGNATURE = { name: 'ECDSA', hash: 'SHA-256' } as const;

export async function generateStoredIdentity(): Promise<StoredIdentity> {
  // extractable = false : la clé privée ne pourra jamais être exportée.
  const keyPair = await crypto.subtle.generateKey(ALGORITHM, false, ['sign', 'verify']);
  const publicKey = toBase64Url(await crypto.subtle.exportKey('raw', keyPair.publicKey));
  return { keyPair, publicKey, installationId: null, deviceId: null };
}

export function identityFromStored(stored: StoredIdentity): DeviceIdentity {
  return {
    publicKey: stored.publicKey,
    installationId: stored.installationId,
    deviceId: stored.deviceId,
    sign: async (message) => toBase64Url(await crypto.subtle.sign(SIGNATURE, stored.keyPair.privateKey, new TextEncoder().encode(message))),
  };
}

// Vérification d'une signature (sert aux essais : le poste fait la sienne).
export async function verifySignature(publicKey: string, message: string, signature: string): Promise<boolean> {
  const key = await crypto.subtle.importKey('raw', fromBase64Url(publicKey), ALGORITHM, false, ['verify']);
  return crypto.subtle.verify(SIGNATURE, key, fromBase64Url(signature), new TextEncoder().encode(message));
}

// Identité gardée en mémoire : essais et environnements sans IndexedDB.
export class MemoryIdentityStore implements IdentityStore {
  stored: StoredIdentity | null = null;

  isAvailable(): boolean {
    return webCryptoAvailable();
  }

  async load(): Promise<DeviceIdentity | null> {
    return this.stored === null ? null : identityFromStored(this.stored);
  }

  async create(): Promise<DeviceIdentity> {
    this.stored = await generateStoredIdentity();
    return identityFromStored(this.stored);
  }

  async remember(installationId: string, deviceId: string): Promise<void> {
    if (this.stored !== null) this.stored = { ...this.stored, installationId, deviceId };
  }

  async clear(): Promise<void> {
    this.stored = null;
  }
}
