import { useEffect, useRef, useState, useSyncExternalStore } from 'react';

import type { RemoteConnection } from './connection.ts';
import { ControlScreen } from './components/ControlScreen.tsx';
import { PairingScreen } from './components/PairingScreen.tsx';
import { loadDeviceName, saveDeviceName } from './device.ts';
import { t, type MessageKey } from './i18n.ts';

interface AppProps {
  connection: RemoteConnection;
  // Code lu dans l'adresse quand la page a été ouverte par le QR code du poste.
  scannedCode: string | null;
}

export function App({ connection, scannedCode }: AppProps) {
  const snapshot = useSyncExternalStore(connection.subscribe, connection.getSnapshot);
  const [deviceName, setDeviceName] = useState(loadDeviceName);
  const codeToSend = useRef(scannedCode);

  // QR code scanné : le code part dès que le poste est joint, sans ressaisie.
  // La confirmation sur le poste reste nécessaire.
  useEffect(() => {
    if (snapshot.phase === 'unpaired' && codeToSend.current !== null) {
      const code = codeToSend.current;
      codeToSend.current = null;
      connection.pair(code, deviceName);
    }
    if (snapshot.phase === 'ready') codeToSend.current = null;
  }, [snapshot.phase, connection, deviceName]);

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
        // refusé ou indisponible (page non sécurisée) : sans conséquence
      });
    return () => {
      released = true;
      void lock?.release();
    };
  }, [snapshot.phase]);

  const pair = (code: string, name: string) => {
    saveDeviceName(name);
    setDeviceName(name);
    connection.pair(code, name);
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
        <div className="banner banner-warn" role="alert">
          <span>{t(`notice.${snapshot.notice.code}`, { detail: snapshot.notice.detail })}</span>
          {snapshot.phase !== 'incompatible' && (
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

        {!showPairing && !showControls && snapshot.phase !== 'incompatible' && (
          <p className="waiting" role="status">
            {t(snapshot.phase === 'offline' ? 'status.offline' : 'status.connecting')}
          </p>
        )}
      </main>

      <footer className="footnote">{t('footer.lan')}</footer>
    </div>
  );
}
