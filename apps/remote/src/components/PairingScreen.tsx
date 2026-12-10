import { useState, type FormEvent } from 'react';

import type { Phase } from '../connection.ts';
import { t } from '../i18n.ts';

interface PairingScreenProps {
  phase: Phase;
  deviceName: string;
  onPair: (code: string, name: string) => void;
  onCancel: () => void;
}

// Saisie du code affiché sur le poste, puis attente de la confirmation de l'opérateur.
export function PairingScreen({ phase, deviceName, onPair, onCancel }: PairingScreenProps) {
  const [code, setCode] = useState('');
  const [name, setName] = useState(deviceName);

  if (phase === 'awaiting-approval' || phase === 'pairing') {
    return (
      <section className="card" aria-live="polite">
        <h1>{t(phase === 'pairing' ? 'pair.sending' : 'pair.waiting.title')}</h1>
        {phase === 'awaiting-approval' && <p>{t('pair.waiting.text', { name: deviceName })}</p>}
        <div className="pulse" aria-hidden="true" />
        <button type="button" className="button" onClick={onCancel}>
          {t('pair.cancel')}
        </button>
      </section>
    );
  }

  const digits = code.replace(/\D/g, '');
  const trimmedName = name.trim();
  const problem = digits.length !== 6 ? t('pair.needCode') : trimmedName === '' ? t('pair.needName') : '';

  const submit = (event: FormEvent) => {
    event.preventDefault();
    if (problem === '') onPair(digits, trimmedName);
  };

  return (
    <form className="card" onSubmit={submit}>
      <h1>{t('pair.title')}</h1>
      <p>{t('pair.intro')}</p>

      <label className="field">
        <span>{t('pair.code')}</span>
        <input
          className="code-input"
          name="pairing-code"
          inputMode="numeric"
          pattern="[0-9 ]*"
          autoComplete="off"
          maxLength={7}
          placeholder="000 000"
          value={code}
          onChange={(event) => setCode(event.target.value.replace(/[^\d ]/g, ''))}
        />
      </label>

      <label className="field">
        <span>{t('pair.name')}</span>
        <input name="device-name" maxLength={40} autoComplete="off" value={name} onChange={(event) => setName(event.target.value)} />
        <small>{t('pair.nameHint')}</small>
      </label>

      <button type="submit" className="button button-primary button-large" disabled={problem !== ''} aria-describedby="pair-problem">
        {t('pair.submit')}
      </button>
      {/* Un bouton grisé dit toujours pourquoi. */}
      <p id="pair-problem" className="hint">
        {problem}
      </p>
      <p className="hint">{t('pair.key')}</p>
    </form>
  );
}
