import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';

import { App } from './App.tsx';
import { RemoteConnection, webSocketTransport } from './connection.ts';
import { browserIdentity, resolveControlUrl, takeScannedPairing } from './device.ts';
import './styles.css';

async function boot(): Promise<void> {
  // Le secret du QR code est lu puis retiré de l'adresse avant toute autre chose.
  const scanned = takeScannedPairing();
  const connection = new RemoteConnection({
    url: await resolveControlUrl(),
    createTransport: webSocketTransport,
    identity: browserIdentity,
  });
  connection.start();

  const container = document.getElementById('root');
  if (container === null) throw new Error('Élément #root introuvable.');
  createRoot(container).render(
    <StrictMode>
      <App connection={connection} scanned={scanned} />
    </StrictMode>,
  );
}

// Mise en cache de l'application pour un lancement sans réseau. Les
// navigateurs ne l'autorisent que sur une page sécurisée (HTTPS ou ce poste).
if ('serviceWorker' in navigator && window.isSecureContext && import.meta.env.PROD) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('./sw.js').catch(() => {
      // sans gravité : la télécommande fonctionne sans cache
    });
  });
}

void boot();
