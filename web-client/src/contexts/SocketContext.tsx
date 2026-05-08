import React, { createContext, useContext, useCallback } from 'react';
import { useWebSocket, type MessageHandler } from '../hooks/useWebSocket';
import { config } from '@/config'; // <-- ИМПОРТ КОНФИГА

// Используем URL из конфига
const WS_URL = config.WS_URL;

interface SocketContextValue {
  isConnected: boolean;
  send: (msg: string) => void;
  on: (status: string, handler: MessageHandler) => void;
  off: (status: string, handler?: MessageHandler) => void; 
}

const SocketContext = createContext<SocketContextValue | null>(null);

export const SocketProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const { isConnected, send, addHandler, removeHandler } = useWebSocket(WS_URL);

  const on = useCallback((status: string, handler: MessageHandler) => {
    addHandler(status, handler);
  }, [addHandler]);

  const off = useCallback((status: string, handler?: MessageHandler) => {
    removeHandler(status, handler);
  }, [removeHandler]);

  return <SocketContext.Provider value={{ isConnected, send, on, off }}>{children}</SocketContext.Provider>;
};

export const useSocket = () => {
  const ctx = useContext(SocketContext);
  if (!ctx) throw new Error('useSocket must be used within SocketProvider');
  return ctx;
};