import React, { createContext, useContext, useEffect, useState, useRef } from 'react';
import { e2ee } from '@/services/e2ee';
import { useSocket } from './SocketContext';

interface E2EEContextValue {
  isReady: boolean;
  hasKeys: boolean;
  publicKey: string | null;
  generateKeys: () => Promise<{ publicKey: string; privateKey: string }>;
  getPublicKeyForUser: (username: string) => Promise<string | null>;
  encryptForUser: (message: string, username: string) => Promise<string>;
  decryptFromUser: (encrypted: string, senderUsername: string) => Promise<string>;
}

const E2EEContext = createContext<E2EEContextValue | null>(null);

export const E2EEProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const [isReady, setIsReady] = useState(false);
  const { send, on, off } = useSocket();
  const keyCache = useRef<Map<string, string | null>>(new Map());
  const pendingRequests = useRef<Map<string, (key: string | null) => void>>(new Map());

  useEffect(() => {
    e2ee.init().then(() => setIsReady(true));

    const handlePublicKey = (payload: string) => {
      const spaceIdx = payload.indexOf(' ');
      if (spaceIdx === -1) return;
      const username = payload.slice(0, spaceIdx);
      let key = payload.slice(spaceIdx + 1);
      
      const finalKey = key === 'NONE' ? null : key;
      
      keyCache.current.set(username, finalKey);
      const resolver = pendingRequests.current.get(username);
      if (resolver) {
        resolver(finalKey);
        pendingRequests.current.delete(username);
      }
    };

    on('PUBLIC_KEY', handlePublicKey);
    return () => off('PUBLIC_KEY', handlePublicKey); // <--- ПЕРЕДАЕМ HANDLER
  }, [on, off]);

  const generateKeys = async () => {
    const keys = e2ee.generateAndSaveKeyPair();
    return keys;
  };

  const getPublicKeyForUser = async (username: string): Promise<string | null> => {
    if (keyCache.current.has(username)) {
      return keyCache.current.get(username)!;
    }
    return new Promise((resolve) => {
      pendingRequests.current.set(username, resolve);
      send(`GET_PUBLIC_KEY ${username}`);
      setTimeout(() => {
        if (pendingRequests.current.has(username)) {
          pendingRequests.current.delete(username);
          resolve(null);
        }
      }, 5000); 
    });
  };

  const encryptForUser = async (message: string, username: string): Promise<string> => {
    const recipientKey = await getPublicKeyForUser(username);
    if (!recipientKey) throw new Error(`Пользователь ${username} еще не создал ключи шифрования. Переписка невозможна.`);
    return e2ee.encryptMessage(message, recipientKey);
  };

  const decryptFromUser = async (encrypted: string, senderUsername: string): Promise<string> => {
    const senderKey = await getPublicKeyForUser(senderUsername);
    if (!senderKey) return encrypted;
    try {
      return e2ee.decryptMessage(encrypted, senderKey);
    } catch (e) {
      return encrypted;
    }
  };

  return (
    <E2EEContext.Provider
      value={{ isReady, hasKeys: e2ee.hasKeys(), publicKey: e2ee.getPublicKey(), generateKeys, getPublicKeyForUser, encryptForUser, decryptFromUser }}
    >
      {children}
    </E2EEContext.Provider>
  );
};

export const useE2EE = () => {
  const ctx = useContext(E2EEContext);
  if (!ctx) throw new Error('useE2EE must be used within E2EEProvider');
  return ctx;
};