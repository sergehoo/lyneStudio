import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';

import { App } from './App.tsx';
import { RemoteConnection, webSocketTransport } from './connection.ts';
import { browserTokens, resolveControlUrl, takePairingCodeFromAddress } from './device.ts';
import './styles.css';

async function boot(): Promise<void> {
  const scannedCode = takePairingCodeFromAddress();
  const connection = new RemoteConnection({
    url: await resolveControlUrl(),
    createTransport: webSocketTransport,
    tokens: browserTokens,
  });
  connection.start();

  const container = document.getElementById('root');
  if (container === null) throw new Error('Élément #root introuvable.');
  createRoot(container).render(
    <StrictMode>
      <App connection={connection} scannedCode={scannedCode} />
    </StrictMode>,
  );
}

// Mise en cache de l'application pour un lancement sans réseau. Les
// navigateurs ne l'autorisent que sur une page sécurisée (HTTPS ou ce poste) :
// sur le réseau local en HTTP, la page fonctionne sans cette étape.
if ('serviceWorker' in navigator && window.isSecureContext && import.meta.env.PROD) {
  window.addEventListener('load', () => {
    navigator.serviceWorker.register('./sw.js').catch(() => {
      // sans gravité : la télécommande fonctionne sans cache
    });
  });
}

void boot();
