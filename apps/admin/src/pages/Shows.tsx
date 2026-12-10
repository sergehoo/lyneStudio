import { useEffect, useState } from 'react';

import type { AdminApi } from '../api.ts';
import { formatDate, formatDateTime, ITEM_KIND_LABELS } from '../format.ts';
import { messageOf, useLoad } from '../hooks.ts';
import { routeTo } from '../router.ts';
import type { Revision, RevisionSummary, ShowSummary } from '../types.ts';
import { Empty, LoadState, Notice } from '../ui.tsx';

export function ShowsList({ api, orgId }: { api: AdminApi; orgId: string }) {
  const [shows, setShows] = useState<ShowSummary[]>([]);
  const [next, setNext] = useState<string | null>(null);
  const [more, setMore] = useState({ busy: false, error: '' });
  const first = useLoad(() => api.shows(orgId), orgId);

  useEffect(() => {
    if (first.data) {
      setShows(first.data.results);
      setNext(first.data.next);
    }
  }, [first.data]);

  const loadMore = async () => {
    setMore({ busy: true, error: '' });
    try {
      const page = await api.shows(orgId, next);
      setShows((current) => [...current, ...page.results]);
      setNext(page.next);
      setMore({ busy: false, error: '' });
    } catch (error) {
      setMore({ busy: false, error: messageOf(error) });
    }
  };

  return (
    <section>
      <header className="section-head">
        <h1>Services</h1>
        <button type="button" onClick={first.reload}>Actualiser</button>
      </header>
      <p className="muted">
        Les services se préparent dans Lyne Studio et se publient depuis le poste (bouton « Lyne Admin »). Chaque publication
        crée une révision, qui ne change plus jamais.
      </p>
      <LoadState state={first}>
        {() => (shows.length === 0 ? (
          <Empty>Aucun service publié pour l'instant.</Empty>
        ) : (
          <table>
            <thead>
              <tr><th>Service</th><th>Révision</th><th>Dernière publication</th></tr>
            </thead>
            <tbody>
              {shows.map((show) => (
                <tr key={show.id}>
                  <td><a href={routeTo(orgId, 'services', show.id)}>{show.title}</a></td>
                  <td>{show.current_revision > 0 ? show.current_revision : <span className="muted">aucune</span>}</td>
                  <td>{formatDateTime(show.updated_at)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        ))}
      </LoadState>
      {next ? <p><button type="button" disabled={more.busy} onClick={() => void loadMore()}>{more.busy ? 'Chargement…' : 'Afficher la suite'}</button></p> : null}
      <Notice text={more.error} failed />
    </section>
  );
}

interface RundownItem {
  kind: string;
  title: string;
  hidden: boolean;
  slides: number;
  notes: string;
}

// Lit le déroulé d'un manifeste sans rien supposer : un contenu d'une autre forme est signalé, pas deviné.
function rundownOf(manifest: Record<string, unknown>): RundownItem[] | null {
  const items = manifest.items;
  if (!Array.isArray(items)) return null;
  return items.map((raw) => {
    const item = (raw && typeof raw === 'object' ? raw : {}) as Record<string, unknown>;
    return {
      kind: typeof item.kind === 'string' ? item.kind : '',
      title: typeof item.title === 'string' ? item.title : '',
      hidden: item.hidden === true,
      slides: Array.isArray(item.slides) ? item.slides.length : 0,
      notes: typeof item.notes === 'string' ? item.notes : '',
    };
  });
}

function authorOf(revision: RevisionSummary): string {
  if (revision.author_installation_name) return `Poste « ${revision.author_installation_name} »`;
  if (revision.author_email) return revision.author_email;
  return revision.author_installation ? 'Un poste retiré depuis' : 'Auteur retiré depuis';
}

function Rundown({ revision }: { revision: Revision }) {
  const items = rundownOf(revision.manifest);
  const date = typeof revision.manifest.date === 'string' ? formatDate(revision.manifest.date) : '';
  const notes = typeof revision.manifest.notes === 'string' ? revision.manifest.notes : '';
  if (items === null) {
    return (
      <>
        <Empty>Le contenu de cette révision n'a pas la forme d'un déroulé Lyne Studio. Le voici tel qu'il a été publié :</Empty>
        <pre className="raw">{JSON.stringify(revision.manifest, null, 2)}</pre>
      </>
    );
  }
  return (
    <>
      {date ? <p className="muted">Date du service : {date}</p> : null}
      {notes ? <p className="notes">{notes}</p> : null}
      {items.length === 0 ? <Empty>Ce déroulé est vide.</Empty> : (
        <ol className="rundown">
          {items.map((item, index) => (
            <li key={index} className={item.kind === 'section' ? 'rundown-section' : item.hidden ? 'rundown-hidden' : undefined}>
              <span className="kind">{ITEM_KIND_LABELS[item.kind] ?? (item.kind || 'Élément')}</span>
              <span className="grow">{item.title || <span className="muted">(sans titre)</span>}</span>
              {item.kind !== 'section' ? <span className="muted">{item.slides} diapo{item.slides > 1 ? 's' : ''}</span> : null}
              {item.hidden ? <span className="tag">masqué</span> : null}
            </li>
          ))}
        </ol>
      )}
    </>
  );
}

export function ShowPage({ api, orgId, showId }: { api: AdminApi; orgId: string; showId: string }) {
  const show = useLoad(() => api.show(orgId, showId), `${orgId}/${showId}`);
  const history = useLoad(() => api.revisions(orgId, showId), `${orgId}/${showId}/revisions`);
  const [chosen, setChosen] = useState<Revision | null>(null);
  const [chosenError, setChosenError] = useState('');

  useEffect(() => {
    setChosen(null);
    setChosenError('');
  }, [showId]);

  const open = async (number: number) => {
    setChosenError('');
    try {
      setChosen(await api.revision(orgId, showId, number));
    } catch (error) {
      setChosenError(messageOf(error));
    }
  };

  return (
    <section>
      <p><a href={routeTo(orgId, 'services')}>← Tous les services</a></p>
      <LoadState state={show}>
        {(detail) => {
          const shown = chosen ?? detail.revision;
          return (
            <>
              <header className="section-head">
                <h1>{detail.title}</h1>
                <button type="button" onClick={() => { setChosen(null); show.reload(); history.reload(); }}>Actualiser</button>
              </header>
              {shown === null ? (
                <Empty>Ce service n'a encore aucune révision publiée.</Empty>
              ) : (
                <div className="columns">
                  <div className="card grow">
                    <h2>
                      Révision {shown.number}
                      {shown.number === detail.current_revision ? <span className="tag ok">courante</span> : <span className="tag warn">ancienne</span>}
                    </h2>
                    <p className="muted">
                      Publiée le {formatDateTime(shown.created_at)} par {authorOf(shown)}.
                      {shown.parent_number ? ` Fait suite à la révision ${shown.parent_number}.` : ' Première révision.'}
                    </p>
                    <Rundown revision={shown} />
                    <p className="muted small">Empreinte : <code>{shown.checksum.slice(0, 16)}…</code></p>
                  </div>
                  <div className="card side">
                    <h2>Historique</h2>
                    <p className="muted small">Une révision publiée n'est ni modifiée ni supprimée.</p>
                    <LoadState state={history}>
                      {(revisions) => (
                        <ul className="rows">
                          {revisions.map((revision) => (
                            <li key={revision.id} className="row">
                              <button type="button" className={revision.number === shown.number ? 'link current' : 'link'}
                                onClick={() => void open(revision.number)}>
                                Révision {revision.number}
                              </button>
                              <span className="muted small">{formatDateTime(revision.created_at)} — {authorOf(revision)}</span>
                            </li>
                          ))}
                        </ul>
                      )}
                    </LoadState>
                    <Notice text={chosenError} failed />
                  </div>
                </div>
              )}
            </>
          );
        }}
      </LoadState>
    </section>
  );
}
