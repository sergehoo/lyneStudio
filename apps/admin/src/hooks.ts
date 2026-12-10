import { useCallback, useEffect, useRef, useState } from 'react';

import { ApiError } from './api.ts';

export interface Loaded<T> {
  data: T | null;
  error: string;
  loading: boolean;
  reload: () => void;
  setData: (value: T) => void;
}

export function messageOf(error: unknown): string {
  if (error instanceof ApiError) return error.detail || error.title;
  return 'Une erreur inattendue est survenue dans la page.';
}

// Charge une donnée, la recharge quand `key` change ou sur demande, et n'applique
// jamais la réponse d'une demande dépassée.
export function useLoad<T>(load: () => Promise<T>, key: string): Loaded<T> {
  const [data, setData] = useState<T | null>(null);
  const [error, setError] = useState('');
  const [loading, setLoading] = useState(true);
  const [turn, setTurn] = useState(0);
  const latest = useRef(load);
  latest.current = load;

  useEffect(() => {
    let current = true;
    setLoading(true);
    setError('');
    latest.current().then(
      (value) => {
        if (!current) return;
        setData(value);
        setLoading(false);
      },
      (failure: unknown) => {
        if (!current) return;
        setError(messageOf(failure));
        setLoading(false);
      },
    );
    return () => {
      current = false;
    };
  }, [key, turn]);

  const reload = useCallback(() => setTurn((value) => value + 1), []);
  return { data, error, loading, reload, setData };
}

// Une action de l'opérateur : en cours, puis réussie ou refusée avec le motif du serveur.
export function useAction(): {
  busy: boolean;
  message: string;
  failed: boolean;
  run: (action: () => Promise<string | void>) => Promise<boolean>;
  clear: () => void;
} {
  const [busy, setBusy] = useState(false);
  const [message, setMessage] = useState('');
  const [failed, setFailed] = useState(false);

  const run = useCallback(async (action: () => Promise<string | void>) => {
    setBusy(true);
    setMessage('');
    setFailed(false);
    try {
      const done = await action();
      setMessage(done ?? '');
      return true;
    } catch (error) {
      setFailed(true);
      setMessage(messageOf(error));
      return false;
    } finally {
      setBusy(false);
    }
  }, []);

  const clear = useCallback(() => {
    setMessage('');
    setFailed(false);
  }, []);
  return { busy, message, failed, run, clear };
}
