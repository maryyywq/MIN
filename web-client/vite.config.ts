/// <reference types="vitest/config" />
import fs from 'node:fs'
import path from 'node:path'
import react from '@vitejs/plugin-react'
import { defineConfig } from 'vite'

// The dev server shares the certificate with the C server, so the browser has to trust only one.
// It is read only when serving: builds and tests must work without it.
function devCertificate() {
  const dir = path.resolve(import.meta.dirname, '../server')
  return {
    key: fs.readFileSync(path.join(dir, 'key.pem')),
    cert: fs.readFileSync(path.join(dir, 'cert.pem')),
  }
}

export default defineConfig(({ command, isPreview }) => ({
  plugins: [react()],
  resolve: {
    alias: { '@': path.resolve(import.meta.dirname, 'src') },
  },
  server: command === 'serve' && !isPreview && !process.env.VITEST
    ? { https: devCertificate(), host: true, port: 5173 }
    : undefined,
}))
