import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vite';

export default defineConfig({
  envDir: fileURLToPath(new URL('.', import.meta.url)),
  server: {
    host: '0.0.0.0',
    port: 5173,
    strictPort: true,
  },
  build: {
    target: 'es2020',
    sourcemap: false,
  },
});
