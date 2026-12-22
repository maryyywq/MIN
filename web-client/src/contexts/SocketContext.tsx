import React, { createContext, useContext } from 'react';
import { config } from '@/config';
import { useWebSocket } from '@/hooks/useWebSocket';

const SocketContext = createContext<ReturnType<typeof useWebSocket> | null>(null);

export const SocketProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => (
  <SocketContext.Provider value={useWebSocket(config.WS_URL)}>{children}</SocketContext.Provider>
);

export const useSocket = () => {
  const ctx = useContext(SocketContext);
  if (!ctx) throw new Error('useSocket must be used within SocketProvider');
  return ctx;
};
