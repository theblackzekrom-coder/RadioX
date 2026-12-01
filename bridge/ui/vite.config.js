import { defineConfig } from 'vite'
import { svelte } from '@sveltejs/vite-plugin-svelte'

export default defineConfig({
  plugins: [svelte()],
  build: {
    cssTarget: 'chrome120',
    cssMinify: false,
  },
  server: {
    proxy: {
      // The mod refuses writes from other origins, so the dev proxy presents
      // the dashboard's own.
      '/api': { target: 'http://127.0.0.1:8103', changeOrigin: true,
                headers: { origin: 'http://127.0.0.1:8103' } },
      '/callback': { target: 'http://127.0.0.1:8103', changeOrigin: true }
    }
  }
})
