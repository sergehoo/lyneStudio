// Client de l'API Lyne Admin v1. Il ne dépend ni de React ni du navigateur :
// la fonction d'envoi (`fetch`) lui est fournie, ce qui permet de l'essayer
// sous Node avec un faux serveur, puis contre la vraie API.
//
// Session : cookie posé par le serveur (HttpOnly : ce code ne le voit jamais).
// Écritures : jeton anti-CSRF demandé au serveur et renvoyé en en-tête.
// Erreurs : application/problem+json, levées sous forme d'ApiError avec leur
// code stable. Rien n'est gardé dans le stockage du navigateur.

import type {
  Asset, AuditPage, Installation, Me, Member, Organization, Page, Provenance, Revision, RevisionSummary, Role,
  ShowDetail, ShowSummary, User, Versioned,
} from './types.ts';

export class ApiError extends Error {
  readonly status: number;
  readonly code: string;
  readonly title: string;
  readonly detail: string;
  readonly extra: Record<string, unknown>;

  constructor(status: number, code: string, title: string, detail: string, extra: Record<string, unknown> = {}) {
    super(detail || title || code);
    this.name = 'ApiError';
    this.status = status;
    this.code = code;
    this.title = title;
    this.detail = detail;
    this.extra = extra;
  }

  // Le serveur n'a pas pu être joint ou a failli : réessayer plus tard a du sens.
  get transient(): boolean {
    return this.code === 'network' || this.status >= 500 || this.status === 429;
  }
}

export type FetchLike = (url: string, init: RequestInit) => Promise<Response>;

export interface AdminApiOptions {
  // Racine de l'API ; vide : même origine que la page.
  base?: string;
  // Appelé quand le serveur ne reconnaît plus la session (expirée, fermée ailleurs).
  onSessionLost?: () => void;
  randomId?: () => string;
  digest?: (bytes: ArrayBuffer) => Promise<string>;
}

// Ce qu'il faut d'un fichier pour le téléverser (un File du navigateur convient).
export interface UploadSource {
  name: string;
  type: string;
  size: number;
  arrayBuffer(): Promise<ArrayBuffer>;
}

export type UploadStage = 'hashing' | 'announcing' | 'sending' | 'verifying';

interface RequestOptions {
  body?: unknown;
  headers?: Record<string, string>;
  quiet401?: boolean;   // un 401 attendu (lecture de la session au démarrage) ne signale pas de perte de session
}

interface Answer<T> {
  data: T;
  headers: Headers;
  status: number;
}

const API = '/api/v1';

export function kindOfMime(mime: string): Asset['kind'] {
  if (mime.startsWith('image/')) return 'image';
  if (mime.startsWith('video/')) return 'video';
  if (mime.startsWith('audio/')) return 'audio';
  return 'other';
}

// Le serveur n'accepte qu'un type « famille/précision » en minuscules.
export function normalizedMime(type: string): string {
  const mime = type.trim().toLowerCase().split(';')[0]?.trim() ?? '';
  return /^[a-z0-9.+-]+\/[a-z0-9.+-]+$/.test(mime) ? mime : 'application/octet-stream';
}

export async function sha256Hex(bytes: ArrayBuffer): Promise<string> {
  const digest = await crypto.subtle.digest('SHA-256', bytes);
  return Array.from(new Uint8Array(digest), (byte) => byte.toString(16).padStart(2, '0')).join('');
}

// Curseur porté par l'adresse « next » d'une page (le serveur la donne absolue).
export function cursorOf(next: string | null | undefined): string | null {
  if (!next) return null;
  try {
    return new URL(next, 'http://lyne.invalid').searchParams.get('cursor');
  } catch {
    return null;
  }
}

export class AdminApi {
  private readonly send: FetchLike;
  private readonly base: string;
  private readonly options: AdminApiOptions;
  private csrf: string | null = null;

  constructor(send: FetchLike, options: AdminApiOptions = {}) {
    this.send = send;
    this.base = (options.base ?? '').replace(/\/+$/, '');
    this.options = options;
  }

  // --- Session -------------------------------------------------------------------------

  // Le compte connecté, ou null si personne ne l'est.
  async me(): Promise<Me | null> {
    try {
      return (await this.request<Me>('GET', '/me', { quiet401: true })).data;
    } catch (error) {
      if (error instanceof ApiError && error.status === 401) return null;
      throw error;
    }
  }

  async login(email: string, password: string): Promise<User> {
    const answer = await this.request<User>('POST', '/auth/login', { body: { email: email.trim(), password }, quiet401: true });
    this.csrf = null;   // le serveur change le jeton à la connexion
    return answer.data;
  }

  async logout(): Promise<void> {
    try {
      await this.request<void>('POST', '/auth/logout', { body: {}, quiet401: true });
    } finally {
      this.csrf = null;
    }
  }

  // --- Organisations ---------------------------------------------------------------------

  async createOrganization(name: string, slug: string): Promise<Organization> {
    return (await this.request<Organization>('POST', '/organizations', { body: { name: name.trim(), slug: slug.trim() } })).data;
  }

  async organization(orgId: string): Promise<Versioned<Organization>> {
    const answer = await this.request<Organization>('GET', `/organizations/${orgId}`);
    return { value: answer.data, etag: answer.headers.get('ETag') ?? '' };
  }

  // `etag` : celui reçu à la lecture. S'il n'est plus courant, le serveur refuse (412) sans rien modifier.
  async updateOrganization(orgId: string, etag: string, changes: Partial<Pick<Organization, 'name' | 'timezone' | 'language'>>): Promise<Versioned<Organization>> {
    const answer = await this.request<Organization>('PATCH', `/organizations/${orgId}`, { body: changes, headers: { 'If-Match': etag } });
    return { value: answer.data, etag: answer.headers.get('ETag') ?? '' };
  }

  async acceptInvitation(membershipId: string): Promise<void> {
    await this.request('POST', `/invitations/${membershipId}/accept`, { body: {} });
  }

  // --- Membres -----------------------------------------------------------------------------

  async members(orgId: string): Promise<Member[]> {
    return (await this.request<Member[]>('GET', `/organizations/${orgId}/members`)).data;
  }

  async invite(orgId: string, email: string, role: Role): Promise<Member> {
    return (await this.request<Member>('POST', `/organizations/${orgId}/members`, { body: { email: email.trim(), role } })).data;
  }

  async updateMember(orgId: string, memberId: string, changes: { role?: Role; status?: 'active' | 'suspended' }): Promise<Member> {
    return (await this.request<Member>('PATCH', `/organizations/${orgId}/members/${memberId}`, { body: changes })).data;
  }

  async removeMember(orgId: string, memberId: string): Promise<void> {
    await this.request('DELETE', `/organizations/${orgId}/members/${memberId}`);
  }

  // --- Services ------------------------------------------------------------------------------

  async shows(orgId: string, cursor: string | null = null, limit = 50): Promise<Page<ShowSummary>> {
    return this.page<ShowSummary>(`/organizations/${orgId}/shows`, { limit: String(limit) }, cursor);
  }

  async show(orgId: string, showId: string): Promise<ShowDetail> {
    return (await this.request<ShowDetail>('GET', `/organizations/${orgId}/shows/${showId}`)).data;
  }

  async revisions(orgId: string, showId: string): Promise<RevisionSummary[]> {
    return (await this.request<RevisionSummary[]>('GET', `/organizations/${orgId}/shows/${showId}/revisions`)).data;
  }

  async revision(orgId: string, showId: string, number: number): Promise<Revision> {
    return (await this.request<Revision>('GET', `/organizations/${orgId}/shows/${showId}/revisions/${number}`)).data;
  }

  // --- Médias -----------------------------------------------------------------------------------

  async assets(orgId: string, cursor: string | null = null, limit = 50): Promise<Page<Asset>> {
    return this.page<Asset>(`/organizations/${orgId}/assets`, { limit: String(limit) }, cursor);
  }

  // Annonce, envoi puis vérification. Le serveur recalcule la taille et l'empreinte : un contenu
  // qui diffère de l'annonce est supprimé, et l'erreur remonte ici.
  async uploadAsset(orgId: string, file: UploadSource, provenance: Provenance, onStage: (stage: UploadStage) => void = () => {}): Promise<Asset> {
    onStage('hashing');
    const bytes = await file.arrayBuffer();
    const sha256 = await (this.options.digest ?? sha256Hex)(bytes);
    const mime = normalizedMime(file.type);

    onStage('announcing');
    const intent = (await this.request<{ asset: Asset; upload_url: string; upload_method: string }>(
      'POST', `/organizations/${orgId}/assets/uploads`,
      { body: { name: file.name.slice(0, 200), kind: kindOfMime(mime), mime, size: file.size, sha256, provenance } },
    )).data;

    onStage('sending');
    // L'adresse signée tient lieu d'autorisation : ni cookie, ni jeton.
    let sent: Response;
    try {
      sent = await this.send(intent.upload_url, {
        method: intent.upload_method || 'PUT',
        headers: { 'Content-Type': mime },
        body: bytes,
        credentials: 'omit',
      });
    } catch {
      throw new ApiError(0, 'network', 'Serveur injoignable', 'Le contenu n\'a pas pu être envoyé : serveur injoignable.');
    }
    if (!sent.ok) throw await this.errorOf(sent);

    onStage('verifying');
    const done = await this.request<Asset>('POST', `/organizations/${orgId}/assets/${intent.asset.id}/complete`, {
      body: {}, headers: { 'Idempotency-Key': this.newId() },
    });
    return done.data;
  }

  // --- Postes -------------------------------------------------------------------------------------

  async installations(orgId: string): Promise<Installation[]> {
    return (await this.request<Installation[]>('GET', `/organizations/${orgId}/installations`)).data;
  }

  async revokeInstallation(orgId: string, installationId: string): Promise<void> {
    await this.request('DELETE', `/organizations/${orgId}/installations/${installationId}`);
  }

  // --- Journal ------------------------------------------------------------------------------------

  async audit(orgId: string, cursor: number | null = null, limit = 50): Promise<AuditPage> {
    const query = new URLSearchParams({ limit: String(limit) });
    if (cursor !== null) query.set('cursor', String(cursor));
    return (await this.request<AuditPage>('GET', `/organizations/${orgId}/audit?${query}`)).data;
  }

  // --- Mécanique -----------------------------------------------------------------------------------

  private newId(): string {
    return (this.options.randomId ?? (() => crypto.randomUUID()))();
  }

  private async page<T>(path: string, query: Record<string, string>, cursor: string | null): Promise<Page<T>> {
    const parameters = new URLSearchParams(query);
    if (cursor) parameters.set('cursor', cursor);
    const answer = await this.request<{ results: T[]; next: string | null }>('GET', `${path}?${parameters}`);
    return { results: answer.data.results ?? [], next: cursorOf(answer.data.next) };
  }

  private async ensureCsrf(): Promise<string> {
    if (this.csrf === null) {
      const answer = await this.raw('GET', '/auth/csrf', {});
      if (!answer.ok) throw await this.errorOf(answer);
      const body = (await answer.json()) as { csrf_token?: string };
      this.csrf = body.csrf_token ?? '';
    }
    return this.csrf;
  }

  private async raw(method: string, path: string, options: RequestOptions): Promise<Response> {
    const headers: Record<string, string> = { Accept: 'application/json, application/problem+json', ...(options.headers ?? {}) };
    const init: RequestInit = { method, headers, credentials: 'include' };
    if (method !== 'GET') {
      headers['X-CSRFToken'] = await this.ensureCsrf();
      if (options.body !== undefined) {
        headers['Content-Type'] = 'application/json';
        init.body = JSON.stringify(options.body);
      }
    }
    try {
      return await this.send(`${this.base}${API}${path}`, init);
    } catch {
      throw new ApiError(0, 'network', 'Serveur injoignable', 'Le serveur Lyne Admin est injoignable. Vérifiez la connexion, puis réessayez.');
    }
  }

  private async request<T>(method: string, path: string, options: RequestOptions = {}): Promise<Answer<T>> {
    let response = await this.raw(method, path, options);
    if (response.status === 403 && method !== 'GET') {
      // Jeton anti-CSRF périmé (session ouverte ou fermée entre-temps) : un seul nouvel essai avec un jeton neuf.
      const refusal = await this.errorOf(response);
      if (refusal.code !== 'csrf_failed') throw refusal;
      this.csrf = null;
      response = await this.raw(method, path, options);
    }
    if (!response.ok) {
      const error = await this.errorOf(response);
      if (error.status === 401 && !options.quiet401) this.options.onSessionLost?.();
      throw error;
    }
    if (response.status === 204) return { data: undefined as T, headers: response.headers, status: response.status };
    const text = await response.text();
    let data: T;
    try {
      data = (text ? JSON.parse(text) : undefined) as T;
    } catch {
      throw new ApiError(response.status, 'bad_response', 'Réponse inattendue', 'Le serveur a renvoyé une réponse illisible.');
    }
    return { data, headers: response.headers, status: response.status };
  }

  private async errorOf(response: Response): Promise<ApiError> {
    let body: Record<string, unknown> = {};
    try {
      const parsed: unknown = JSON.parse(await response.text());
      if (parsed && typeof parsed === 'object' && !Array.isArray(parsed)) body = parsed as Record<string, unknown>;
    } catch {
      // réponse sans corps JSON : décrite par son seul statut
    }
    const text = (value: unknown): string => (typeof value === 'string' ? value : '');
    const status = response.status;
    const code = text(body.code) || (status >= 500 ? 'server_error' : status >= 300 && status < 400 ? 'bad_response' : 'error');
    const title = text(body.title) || (status >= 500 ? 'Erreur du serveur' : 'Requête refusée');
    const detail = text(body.detail)
      || (status >= 500 ? 'Le serveur a rencontré une erreur. Réessayez dans un instant.' : `Le serveur a refusé la requête (${status}).`);
    const { type: _type, title: _title, status: _status, detail: _detail, code: _code, instance: _instance, ...extra } = body;
    return new ApiError(status, code, title, detail, extra);
  }
}

// Messages de validation renvoyés champ par champ par le serveur (« errors »), mis à plat pour l'affichage.
export function fieldErrors(error: unknown): string[] {
  if (!(error instanceof ApiError)) return [];
  const errors = error.extra.errors;
  if (!errors || typeof errors !== 'object') return [];
  const lines: string[] = [];
  for (const [field, messages] of Object.entries(errors as Record<string, unknown>)) {
    const list = Array.isArray(messages) ? messages : [messages];
    for (const message of list) {
      if (typeof message === 'string') lines.push(field === 'non_field_errors' ? message : `${field} : ${message}`);
    }
  }
  return lines;
}
