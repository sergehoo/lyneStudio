import { useEffect, useRef, useState, useSyncExternalStore } from 'react';

import type { RemoteConnection } from './connection.ts';
import { ControlScreen } from './components/ControlScreen.tsx';
import { PairingScreen } from './components/PairingScreen.tsx';
import { guessPlatform, loadDeviceName, saveDeviceName, type ScannedPairing } from './device.ts';
import { t, type MessageKey } from './i18n.ts';

interface AppProps {
  connection: RemoteConnection;
  // Jumelage lu dans l'adresse quand la page a été ouverte par le QR code du poste.
  scanned: ScannedPairing | null;
}

export function App({ connection, scanned }: AppProps) {
  const snapshot = useSyncExternalStore(connection.subscribe, connection.getSnapshot);
  const [deviceName, setDeviceName] = useState(loadDeviceName);
  const toSend = useRef(scanned);
  const platform = guessPlatform(window.navigator.userAgent);

  // QR code scanné : la demande part dès que le poste est joint, sans ressaisie.
  // L'approbation sur le poste reste nécessaire.
  useEffect(() => {
    if (snapshot.phase === 'unpaired' && toSend.current !== null) {
      const pairing = toSend.current;
      toSend.current = null;
      void connection.pairWithSecret(pairing.pairingId, pairing.secret, { name: deviceName, platform });
    }
    if (snapshot.phase === 'ready') toSend.current = null;
  }, [snapshot.phase, connection, deviceName, platform]);

  // Écran maintenu allumé pendant le pilotage, là où le navigateur le permet.
  useEffect(() => {
    if (snapshot.phase !== 'ready' || !('wakeLock' in navigator)) return;
    let released = false;
    let lock: WakeLockSentinel | null = null;
    navigator.wakeLock
      .request('screen')
      .then((sentinel) => {
        if (released) void sentinel.release();
        else lock = sentinel;
      })
      .catch(() => {
        // refusé ou indisponible : sans conséquence
      });
    return () => {
      released = true;
      void lock?.release();
    };
  }, [snapshot.phase]);

  const pair = (code: string, name: string) => {
    saveDeviceName(name);
    setDeviceName(name);
    void connection.pairWithCode(code, { name, platform });
  };

  let statusKey: MessageKey;
  let statusTone: 'ok' | 'warn' | 'error' | 'dim';
  switch (snapshot.phase) {
    case 'ready':
      statusKey = 'status.ready';
      statusTone = 'ok';
      break;
    case 'offline':
      statusKey = 'chip.offline';
      statusTone = 'error';
      break;
    case 'incompatible':
      statusKey = 'status.incompatible';
      statusTone = 'error';
      break;
    case 'unsupported':
      statusKey = 'status.unsupported';
      statusTone = 'error';
      break;
    case 'unpaired':
    case 'pairing':
    case 'awaiting-approval':
      statusKey = 'status.unpaired';
      statusTone = 'warn';
      break;
    default:
      statusKey = 'chip.connecting';
      statusTone = 'dim';
  }

  const blocked = snapshot.phase === 'incompatible' || snapshot.phase === 'unsupported';
  const showControls = snapshot.state !== null && (snapshot.phase === 'ready' || snapshot.phase === 'offline');
  const showPairing = snapshot.phase === 'unpaired' || snapshot.phase === 'pairing' || snapshot.phase === 'awaiting-approval';

  return (
    <div className="app">
      <header className="topbar">
        <div className="topbar-title">
          <strong>{t('app.title')}</strong>
          {snapshot.station !== '' && <span className="station">{snapshot.station}</span>}
        </div>
        <span className={`chip chip-${statusTone}`} role="status">
          {t(statusKey)}
          {snapshot.phase === 'ready' && snapshot.role !== null && ` · ${t(`role.${snapshot.role}`)}`}
        </span>
      </header>

      {snapshot.notice !== null && (
        <div className={`banner ${blocked ? 'banner-error' : 'banner-warn'}`} role="alert" data-testid="notice">
          <span>{t(`notice.${snapshot.notice.code}`, { detail: snapshot.notice.detail })}</span>
          {!blocked && (
            <button type="button" className="link" onClick={() => connection.dismissNotice()}>
              {t('notice.dismiss')}
            </button>
          )}
        </div>
      )}

      <main className="content">
        {showPairing && (
          <PairingScreen
            phase={snapshot.phase}
            deviceName={deviceName}
            onPair={pair}
            onCancel={() => connection.cancelPairing()}
          />
        )}

        {showControls && <ControlScreen snapshot={snapshot} connection={connection} />}

        {!showPairing && !showControls && !blocked && (
          <p className="waiting" role="status">
            {t(snapshot.phase === 'offline' ? 'status.offline' : 'status.connecting')}
          </p>
        )}
      </main>

      {!blocked && <footer className="footnote">{t(snapshot.secure ? 'footer.secure' : 'footer.local')}</footer>}
    </div>
  );
}
