// Adresses de l'interface, portées par le fragment (« #/… ») : la page se
// recharge et se partage sans que le serveur ait à connaître ces chemins.

export type Section = 'services' | 'medias' | 'membres' | 'postes' | 'journal' | 'reglages';

export const SECTIONS: Section[] = ['services', 'medias', 'membres', 'postes', 'journal', 'reglages'];

export interface Route {
  orgId: string | null;
  section: Section;
  itemId: string | null;
}

export function parseRoute(hash: string): Route {
  const parts = hash.replace(/^#\/?/, '').split('/').filter(Boolean).map(decodeURIComponent);
  if (parts[0] !== 'o' || !parts[1]) return { orgId: null, section: 'services', itemId: null };
  const section = SECTIONS.includes(parts[2] as Section) ? (parts[2] as Section) : 'services';
  return { orgId: parts[1], section, itemId: parts[3] ?? null };
}

export function routeTo(orgId: string | null, section: Section = 'services', itemId: string | null = null): string {
  if (!orgId) return '#/';
  const base = `#/o/${encodeURIComponent(orgId)}/${section}`;
  return itemId ? `${base}/${encodeURIComponent(itemId)}` : base;
}
