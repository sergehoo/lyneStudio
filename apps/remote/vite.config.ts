import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

// La page compilée est servie par Lyne Studio lui-même (chemins relatifs,
// aucun appel à un service extérieur, aucune police ni script distant).
export default defineConfig({
  plugins: [react()],
  base: './',
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    sourcemap: false,
    target: 'es2020',
  },
  server: {
    host: '127.0.0.1',
    port: 5173,
  },
});
