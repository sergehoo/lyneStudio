import { useEffect, useState } from 'react';

import type { AdminApi } from '../api.ts';
import { actionLabel, actorLabel, formatDateTime, outcomeLabel } from '../format.ts';
import { messageOf, useLoad } from '../hooks.ts';
import type { AuditEvent } from '../types.ts';
import { Empty, LoadState, Notice } from '../ui.tsx';

function detailsOf(event: AuditEvent): string {
  const parts = Object.entries(event.metadata).map(([key, value]) => `${key} : ${String(value)}`);
  if (event.resource_type) parts.unshift(`${event.resource_type} ${event.resource_id.slice(0, 8)}`);
  return parts.join(' · ');
}

export function AuditPage({ api, orgId }: { api: AdminApi; orgId: string }) {
  const [events, setEvents] = useState<AuditEvent[]>([]);
  const [next, setNext] = useState<number | null>(null);
  const [more, setMore] = useState({ busy: false, error: '' });
  const first = useLoad(() => api.audit(orgId), orgId);

  useEffect(() => {
    if (first.data) {
      setEvents(first.data.events);
      setNext(first.data.next_cursor);
    }
  }, [first.data]);

  const loadMore = async () => {
    setMore({ busy: true, error: '' });
    try {
      const page = await api.audit(orgId, next);
      setEvents((current) => [...current, ...page.events]);
      setNext(page.next_cursor);
      setMore({ busy: false, error: '' });
    } catch (error) {
      setMore({ busy: false, error: messageOf(error) });
    }
  };

  return (
    <section>
      <header className="section-head">
        <h1>Journal</h1>
        <button type="button" onClick={first.reload}>Actualiser</button>
      </header>
      <p className="muted">
        Ce qui a été fait dans l'organisation, par qui et quand. Le journal est en ajout seul : rien n'y est modifié ni effacé.
        Il ne contient ni mot de passe, ni clé, ni contenu de service.
      </p>
      <LoadState state={first}>
        {() => (events.length === 0 ? (
          <Empty>Aucun événement.</Empty>
        ) : (
          <table>
            <thead>
              <tr><th>Date</th><th>Qui</th><th>Quoi</th><th>Issue</th><th>Détails</th></tr>
            </thead>
            <tbody>
              {events.map((event) => (
                <tr key={event.id}>
                  <td className="nowrap">{formatDateTime(event.created_at)}</td>
                  <td>{actorLabel(event.actor)}</td>
                  <td>{actionLabel(event.action)}</td>
                  <td><span className={event.outcome === 'ok' ? 'tag ok' : 'tag warn'}>{outcomeLabel(event.outcome)}</span></td>
                  <td className="muted small">{detailsOf(event)}</td>
                </tr>
              ))}
            </tbody>
          </table>
        ))}
      </LoadState>
      {next !== null ? <p><button type="button" disabled={more.busy} onClick={() => void loadMore()}>{more.busy ? 'Chargement…' : 'Afficher les événements plus anciens'}</button></p> : null}
      <Notice text={more.error} failed />
    </section>
  );
}
