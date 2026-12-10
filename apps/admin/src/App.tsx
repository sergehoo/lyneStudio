import { useCallback, useEffect, useMemo, useState } from 'react';

import { AdminApi } from './api.ts';
import { messageOf } from './hooks.ts';
import { AssetsPage } from './pages/Assets.tsx';
import { AuditPage } from './pages/Audit.tsx';
import { InstallationsPage } from './pages/Installations.tsx';
import { Login } from './pages/Login.tsx';
import { MembersPage } from './pages/Members.tsx';
import { Organizations } from './pages/Organizations.tsx';
import { SettingsPage } from './pages/Settings.tsx';
import { ShowPage, ShowsList } from './pages/Shows.tsx';
import { can, ROLE_LABELS } from './permissions.ts';
import { parseRoute, routeTo } from './router.ts';
import type { Section } from './router.ts';
import type { Me, MembershipSummary, Permission } from './types.ts';

type Session =
  | { state: 'loading' }
  | { state: 'anonymous'; notice: string }
  | { state: 'unreachable'; message: string }
  | { state: 'signed-in'; me: Me };

const NAVIGATION: { section: Section; label: string; needs: Permission }[] = [
  { section: 'services', label: 'Services', needs: 'shows.read' },
  { section: 'medias', label: 'Médias', needs: 'assets.read' },
  { section: 'membres', label: 'Membres', needs: 'members.read' },
  { section: 'postes', label: 'Postes', needs: 'devices.read' },
  { section: 'journal', label: 'Journal', needs: 'audit.read' },
  { section: 'reglages', label: 'Réglages', needs: 'org.settings.read' },
];

export function App() {
  const [session, setSession] = useState<Session>({ state: 'loading' });
  const [route, setRoute] = useState(() => parseRoute(window.location.hash));

  const api = useMemo(() => new AdminApi((url, init) => fetch(url, init), {
    base: import.meta.env.VITE_LYNE_API_BASE ?? '',
    onSessionLost: () => setSession({ state: 'anonymous', notice: 'Votre session a pris fin. Reconnectez-vous pour continuer.' }),
  }), []);

  const refresh = useCallback(async () => {
    try {
      const me = await api.me();
      setSession(me ? { state: 'signed-in', me } : { state: 'anonymous', notice: '' });
    } catch (error) {
      setSession({ state: 'unreachable', message: messageOf(error) });
    }
  }, [api]);

  useEffect(() => {
    void refresh();
  }, [refresh]);

  useEffect(() => {
    const onChange = () => setRoute(parseRoute(window.location.hash));
    window.addEventListener('hashchange', onChange);
    return () => window.removeEventListener('hashchange', onChange);
  }, []);

  if (session.state === 'loading') return <main className="login"><p className="muted">Chargement…</p></main>;
  if (session.state === 'unreachable') {
    return (
      <main className="login">
        <div className="card">
          <h1>Lyne Admin</h1>
          <p className="notice notice-error" role="alert">{session.message}</p>
          <button type="button" className="primary" onClick={() => { setSession({ state: 'loading' }); void refresh(); }}>Réessayer</button>
          <p className="muted small">Lyne Studio continue de fonctionner sans ce serveur.</p>
        </div>
      </main>
    );
  }
  if (session.state === 'anonymous') return <Login api={api} notice={session.notice} onSignedIn={() => void refresh()} />;

  const { me } = session;
  const membership = me.organizations.find((entry) => entry.organization_id === route.orgId) ?? null;
  const signOut = async () => {
    try {
      await api.logout();
    } finally {
      window.location.hash = '#/';
      setSession({ state: 'anonymous', notice: 'Vous êtes déconnecté.' });
    }
  };

  return (
    <div className="shell">
      <header className="topbar">
        <a className="brand" href="#/">Lyne Admin</a>
        {membership ? (
          <span className="org">
            <strong>{membership.name}</strong>
            <span className="tag">{ROLE_LABELS[membership.role]}</span>
            {me.organizations.length > 1 ? <a href="#/">Changer</a> : null}
          </span>
        ) : null}
        <span className="grow" />
        <span className="muted">{me.user.email}</span>
        <button type="button" onClick={() => void signOut()}>Se déconnecter</button>
      </header>
      {membership ? <Organization api={api} me={me} membership={membership} section={route.section} itemId={route.itemId} onChanged={() => void refresh()} />
        : route.orgId ? (
          <main className="page narrow">
            <p className="notice notice-error" role="alert">Cette organisation n'existe pas, ou votre compte n'y a pas accès.</p>
            <p><a href="#/">Revenir à vos organisations</a></p>
          </main>
        ) : <Organizations api={api} me={me} onChanged={() => void refresh()} />}
    </div>
  );
}

function Organization(props: { api: AdminApi; me: Me; membership: MembershipSummary; section: Section; itemId: string | null; onChanged: () => void }) {
  const { api, me, membership, section, itemId } = props;
  const orgId = membership.organization_id;
  const allowed = NAVIGATION.filter((entry) => can(membership, entry.needs));
  const current = allowed.find((entry) => entry.section === section);

  let page;
  if (!current) {
    // Rubrique que ce rôle ne voit pas (adresse saisie à la main) : on le dit, sans rien demander au serveur.
    page = <p className="notice notice-error" role="alert">Votre rôle ({ROLE_LABELS[membership.role]}) ne donne pas accès à cette rubrique.</p>;
  } else if (section === 'services') {
    page = itemId ? <ShowPage api={api} orgId={orgId} showId={itemId} /> : <ShowsList api={api} orgId={orgId} />;
  } else if (section === 'medias') {
    page = <AssetsPage api={api} orgId={orgId} membership={membership} />;
  } else if (section === 'membres') {
    page = <MembersPage api={api} orgId={orgId} membership={membership} ownEmail={me.user.email} />;
  } else if (section === 'postes') {
    page = <InstallationsPage api={api} orgId={orgId} membership={membership} />;
  } else if (section === 'journal') {
    page = <AuditPage api={api} orgId={orgId} />;
  } else {
    page = <SettingsPage api={api} orgId={orgId} membership={membership} onRenamed={props.onChanged} />;
  }

  return (
    <div className="workspace">
      <nav className="sidebar" aria-label="Rubriques">
        {allowed.map((entry) => (
          <a key={entry.section} href={routeTo(orgId, entry.section)} className={entry.section === section ? 'active' : undefined}
            aria-current={entry.section === section ? 'page' : undefined}>
            {entry.label}
          </a>
        ))}
      </nav>
      <main className="page">{page}</main>
    </div>
  );
}
