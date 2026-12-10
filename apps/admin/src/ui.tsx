// Petits composants partagés par les écrans.

import { useState } from 'react';
import type { ReactNode } from 'react';

import type { Loaded } from './hooks.ts';

export function Notice({ text, failed }: { text: string; failed?: boolean }) {
  if (!text) return null;
  return <p className={failed ? 'notice notice-error' : 'notice notice-ok'} role={failed ? 'alert' : 'status'}>{text}</p>;
}

// État d'un chargement : en cours, échec (avec nouvel essai), ou contenu.
export function LoadState<T>({ state, children }: { state: Loaded<T>; children: (data: T) => ReactNode }) {
  if (state.error) {
    return (
      <div className="notice notice-error" role="alert">
        {state.error} <button type="button" className="link" onClick={state.reload}>Réessayer</button>
      </div>
    );
  }
  if (state.data === null) return <p className="muted">{state.loading ? 'Chargement…' : ''}</p>;
  return <>{children(state.data)}</>;
}

// Bouton d'une action qui ne se rattrape pas : il demande confirmation sur place, en disant ce qui va se passer.
export function ConfirmButton(props: {
  label: string;
  confirmLabel: string;
  message: string;
  disabled?: boolean;
  reason?: string;
  onConfirm: () => void;
}) {
  const [asking, setAsking] = useState(false);
  if (!asking) {
    return (
      <button type="button" className="danger" disabled={props.disabled} title={props.disabled ? props.reason : undefined}
        onClick={() => setAsking(true)}>
        {props.label}
      </button>
    );
  }
  return (
    <span className="confirm">
      <span className="confirm-text">{props.message}</span>
      <button type="button" className="danger solid" onClick={() => { setAsking(false); props.onConfirm(); }}>{props.confirmLabel}</button>
      <button type="button" onClick={() => setAsking(false)}>Annuler</button>
    </span>
  );
}

// Bouton grisé qui dit pourquoi, par une infobulle et pour les lecteurs d'écran.
export function Guarded(props: { allowed: boolean; reason: string; children: (disabled: boolean, title: string | undefined) => ReactNode }) {
  return <>{props.children(!props.allowed, props.allowed ? undefined : props.reason)}</>;
}

export function Empty({ children }: { children: ReactNode }) {
  return <p className="empty">{children}</p>;
}
