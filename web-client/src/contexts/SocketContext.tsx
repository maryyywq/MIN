import React, { createContext, useContext, useCallback } from 'react';
import { useWebSocket } from '../hooks/useWebSocket';

const WS_URL = 'ws://localhost:8081';

interface SocketContextValue {
  isConnected: boolean;
  send: (msg: string) => void;
  on: (status: string, handler: (payload: string, multiline?: string) => void) => void;
  off: (status: string) => void;
}

const SocketContext = createContext<SocketContextValue | null>(null);

export const SocketProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const { isConnected, send, addHandler, removeHandler } = useWebSocket(WS_URL);

  const on = useCallback((status: string, handler: (payload: string, multiline?: string) => void) => {
    addHandler(status, handler);
  }, [addHandler]);

  const off = useCallback((status: string) => {
    removeHandler(status);
  }, [removeHandler]);

  const value: SocketContextValue = {
    isConnected,
    send,
    on,
    off,
  };

  return <SocketContext.Provider value={value}>{children}</SocketContext.Provider>;
};

export const useSocket = () => {
  const ctx = useContext(SocketContext);
  if (!ctx) throw new Error('useSocket must be used within SocketProvider');
  return ctx;
};