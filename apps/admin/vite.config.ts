import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

// En développement, l'interface et l'API partagent la même origine : le
// serveur de Vite relaie /api vers l'API lancée sur ce poste. C'est aussi la
// forme de déploiement recommandée (un seul nom, / pour l'interface et /api
// pour l'API), qui évite tout réglage de partage entre origines.
const api = process.env.LYNE_API_PROXY ?? 'http://127.0.0.1:8010';
const port = Number(process.env.LYNE_ADMIN_PORT ?? 5174);
// L'en-tête Host d'origine est gardé : l'API y confronte l'origine de la page (protection anti-CSRF).
const proxy = { '/api': { target: api, changeOrigin: false } };

export default defineConfig({
  plugins: [react()],
  base: './',
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    sourcemap: false,
    target: 'es2022',
  },
  server: {
    host: '127.0.0.1',
    port,
    strictPort: true,
    proxy,
  },
  // « vite preview » sert la version compilée (dist/) de la même façon : c'est elle qui serait déployée.
  preview: {
    host: '127.0.0.1',
    port,
    strictPort: true,
    proxy,
  },
});
