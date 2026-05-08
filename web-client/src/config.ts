export const config = {
  // Берем из .env, но если файла нет, используем localhost по умолчанию
  WS_URL: import.meta.env.VITE_WS_URL || 'wss://localhost:8081',
  API_URL: import.meta.env.VITE_API_URL || 'https://localhost:8081'
};