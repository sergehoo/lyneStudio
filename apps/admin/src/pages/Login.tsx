import { useState } from 'react';
import type { FormEvent } from 'react';

import type { AdminApi } from '../api.ts';
import { useAction } from '../hooks.ts';
import { Notice } from '../ui.tsx';

export function Login({ api, notice, onSignedIn }: { api: AdminApi; notice: string; onSignedIn: () => void }) {
  const [email, setEmail] = useState('');
  const [password, setPassword] = useState('');
  const action = useAction();

  const submit = (event: FormEvent) => {
    event.preventDefault();
    void action.run(async () => {
      await api.login(email, password);
      setPassword('');
      onSignedIn();
    });
  };

  return (
    <main className="login">
      <form className="card" onSubmit={submit}>
        <h1>Lyne Admin</h1>
        <p className="muted">Gestion de votre organisation : membres, services, médias et postes Lyne Studio.</p>
        {notice && !action.message ? <Notice text={notice} /> : null}
        <label>
          Adresse e-mail
          <input type="email" name="email" autoComplete="username" value={email} required autoFocus
            onChange={(event) => setEmail(event.target.value)} />
        </label>
        <label>
          Mot de passe
          <input type="password" name="password" autoComplete="current-password" value={password} required
            onChange={(event) => setPassword(event.target.value)} />
        </label>
        <button type="submit" className="primary" disabled={action.busy}>{action.busy ? 'Connexion…' : 'Se connecter'}</button>
        <Notice text={action.message} failed={action.failed} />
        <p className="muted small">
          Il n'existe pas d'inscription publique : un compte est créé par la personne qui administre le serveur.
          La projection, elle, ne dépend jamais de cette interface.
        </p>
      </form>
    </main>
  );
}
