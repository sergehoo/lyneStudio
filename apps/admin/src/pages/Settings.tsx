import { useEffect, useState } from 'react';
import type { FormEvent } from 'react';

import type { AdminApi } from '../api.ts';
import { ApiError, fieldErrors } from '../api.ts';
import { formatDateTime } from '../format.ts';
import { useAction, useLoad } from '../hooks.ts';
import { can, whyNot } from '../permissions.ts';
import type { MembershipSummary } from '../types.ts';
import { LoadState, Notice } from '../ui.tsx';

export function SettingsPage({ api, orgId, membership, onRenamed }: { api: AdminApi; orgId: string; membership: MembershipSummary; onRenamed: () => void }) {
  const organization = useLoad(() => api.organization(orgId), orgId);
  const save = useAction();
  const [name, setName] = useState('');
  const [timezone, setTimezone] = useState('');
  const [language, setLanguage] = useState('fr');
  const [details, setDetails] = useState<string[]>([]);
  const [stale, setStale] = useState(false);
  const mayEdit = can(membership, 'org.settings.write');

  useEffect(() => {
    if (organization.data) {
      setName(organization.data.value.name);
      setTimezone(organization.data.value.timezone);
      setLanguage(organization.data.value.language);
      setStale(false);
    }
  }, [organization.data]);

  const submit = (event: FormEvent) => {
    event.preventDefault();
    const read = organization.data;
    if (!read) return;
    setDetails([]);
    void save.run(async () => {
      try {
        // Seuls les réglages réellement modifiés partent : le journal dit alors exactement ce qui a changé.
        const changes: { name?: string; timezone?: string; language?: string } = {};
        if (name.trim() !== read.value.name) changes.name = name.trim();
        if (timezone.trim() !== read.value.timezone) changes.timezone = timezone.trim();
        if (language !== read.value.language) changes.language = language;
        if (Object.keys(changes).length === 0) return 'Rien n\'a changé.';
        const updated = await api.updateOrganization(orgId, read.etag, changes);
        organization.setData(updated);
        onRenamed();
        return 'Réglages enregistrés.';
      } catch (error) {
        setDetails(fieldErrors(error));
        // Quelqu'un d'autre a modifié l'organisation entre-temps : rien n'a été écrasé, il faut relire.
        if (error instanceof ApiError && error.status === 412) setStale(true);
        throw error;
      }
    });
  };

  return (
    <section>
      <header className="section-head">
        <h1>Réglages de l'organisation</h1>
      </header>
      <LoadState state={organization}>
        {(read) => (
          <form className="card stack" onSubmit={submit}>
            <fieldset disabled={!mayEdit || save.busy} title={mayEdit ? undefined : whyNot(membership, 'de modifier les réglages')}>
              <label>
                Nom
                <input value={name} maxLength={120} required onChange={(event) => setName(event.target.value)} />
              </label>
              <div className="grid">
                <label>
                  Fuseau horaire
                  <input value={timezone} maxLength={64} required placeholder="Europe/Paris" onChange={(event) => setTimezone(event.target.value)} />
                </label>
                <label>
                  Langue
                  <select value={language} onChange={(event) => setLanguage(event.target.value)}>
                    <option value="fr">Français</option>
                    <option value="en">Anglais</option>
                    {language !== 'fr' && language !== 'en' ? <option value={language}>{language}</option> : null}
                  </select>
                </label>
              </div>
              <div><button type="submit" className="primary">{save.busy ? 'Enregistrement…' : 'Enregistrer'}</button></div>
            </fieldset>
            {!mayEdit ? <p className="muted small">{whyNot(membership, 'de modifier les réglages')}</p> : null}
            <Notice text={save.message} failed={save.failed} />
            {stale ? (
              <p className="notice notice-error">
                Vos modifications n'ont pas été enregistrées et rien n'a été écrasé.{' '}
                <button type="button" className="link" onClick={() => { save.clear(); organization.reload(); }}>Relire les réglages actuels</button>
              </p>
            ) : null}
            {details.length > 0 ? <ul className="notice notice-error">{details.map((line) => <li key={line}>{line}</li>)}</ul> : null}
            <p className="muted small">
              Nom court : <code>{read.value.slug}</code> · créée le {formatDateTime(read.value.created_at)} · modifiée le {formatDateTime(read.value.updated_at)}
            </p>
          </form>
        )}
      </LoadState>
    </section>
  );
}
