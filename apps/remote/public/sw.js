// Service worker de Lyne Remote : garde une copie de l'application pour
// qu'elle s'ouvre même si le poste de régie met un instant à répondre.
// Réseau d'abord (le poste peut avoir été mis à jour), copie locale en secours.
// Il ne met en cache ni config.json ni aucun échange avec le serveur de
// contrôle, qui passe par WebSocket.

const CACHE = 'lyne-remote-v1';

self.addEventListener('install', () => {
  self.skipWaiting();
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches
      .keys()
      .then((names) => Promise.all(names.filter((name) => name !== CACHE).map((name) => caches.delete(name))))
      .then(() => self.clients.claim()),
  );
});

self.addEventListener('fetch', (event) => {
  const request = event.request;
  const url = new URL(request.url);
  if (request.method !== 'GET' || url.origin !== self.location.origin || url.pathname.endsWith('/config.json')) return;

  event.respondWith(
    fetch(request)
      .then((response) => {
        if (response.ok) {
          const copy = response.clone();
          caches.open(CACHE).then((cache) => cache.put(request, copy));
        }
        return response;
      })
      .catch(() => caches.match(request, { ignoreSearch: true }).then((cached) => cached ?? Response.error())),
  );
});
