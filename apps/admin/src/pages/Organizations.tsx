import { useState } from 'react';
import type { FormEvent } from 'react';

import type { AdminApi } from '../api.ts';
import { fieldErrors } from '../api.ts';
import { slugOf } from '../format.ts';
import { useAction } from '../hooks.ts';
import { ROLE_LABELS } from '../permissions.ts';
import { routeTo } from '../router.ts';
import type { Me } from '../types.ts';
import { Empty, Notice } from '../ui.tsx';

export function Organizations({ api, me, onChanged }: { api: AdminApi; me: Me; onChanged: () => void }) {
  const [name, setName] = useState('');
  const [slug, setSlug] = useState('');
  const [slugTouched, setSlugTouched] = useState(false);
  const [details, setDetails] = useState<string[]>([]);
  const create = useAction();
  const accept = useAction();

  const submit = (event: FormEvent) => {
    event.preventDefault();
    setDetails([]);
    void create.run(async () => {
      try {
        const organization = await api.createOrganization(name, slug || slugOf(name));
        setName('');
        setSlug('');
        setSlugTouched(false);
        onChanged();
        return `« ${organization.name} » est créée : vous en êtes propriétaire.`;
      } catch (error) {
        setDetails(fieldErrors(error));
        throw error;
      }
    });
  };

  return (
    <main className="page narrow">
      <h1>Vos organisations</h1>

      {me.invitations.length > 0 ? (
        <section className="card">
          <h2>Invitations</h2>
          <ul className="rows">
            {me.invitations.map((invitation) => (
              <li key={invitation.id} className="row">
                <div className="grow">
                  <strong>{invitation.name}</strong>
                  <span className="muted">Rôle proposé : {ROLE_LABELS[invitation.role]}</span>
                </div>
                <button type="button" className="primary" disabled={accept.busy}
                  onClick={() => void accept.run(async () => {
                    await api.acceptInvitation(invitation.id);
                    onChanged();
                    return `Vous avez rejoint « ${invitation.name} ».`;
                  })}>
                  Accepter
                </button>
              </li>
            ))}
          </ul>
          <Notice text={accept.message} failed={accept.failed} />
        </section>
      ) : null}

      <section className="card">
        {me.organizations.length === 0 ? (
          <Empty>Ce compte n'appartient encore à aucune organisation. Créez-en une ci-dessous, ou demandez une invitation.</Empty>
        ) : (
          <ul className="rows">
            {me.organizations.map((membership) => (
              <li key={membership.id} className="row">
                <a className="grow row-link" href={routeTo(membership.organization_id)}>
                  <strong>{membership.name}</strong>
                  <span className="muted">{ROLE_LABELS[membership.role]}</span>
                </a>
                <a className="button" href={routeTo(membership.organization_id)}>Ouvrir</a>
              </li>
            ))}
          </ul>
        )}
        {!accept.failed && me.invitations.length === 0 ? <Notice text={accept.message} /> : null}
      </section>

      <section className="card">
        <h2>Créer une organisation</h2>
        <form className="stack" onSubmit={submit}>
          <label>
            Nom
            <input value={name} maxLength={120} required placeholder="Par exemple : Assemblée de la Colline"
              onChange={(event) => {
                setName(event.target.value);
                if (!slugTouched) setSlug(slugOf(event.target.value));
              }} />
          </label>
          <label>
            Nom court (adresse)
            <input value={slug} maxLength={50} required pattern="[a-z0-9]+(-[a-z0-9]+)*"
              title="Minuscules, chiffres et tirets"
              onChange={(event) => {
                setSlugTouched(true);
                setSlug(event.target.value);
              }} />
          </label>
          <div>
            <button type="submit" className="primary" disabled={create.busy}>{create.busy ? 'Création…' : 'Créer'}</button>
          </div>
          <Notice text={create.message} failed={create.failed} />
          {details.length > 0 ? <ul className="notice notice-error">{details.map((line) => <li key={line}>{line}</li>)}</ul> : null}
        </form>
      </section>
    </main>
  );
}
