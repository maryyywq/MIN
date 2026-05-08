import React, { createContext, useContext, useState, useEffect, useRef } from 'react';
import { useSocket } from './SocketContext';
import { useE2EE } from './E2EEContext';
import { e2ee } from '@/services/e2ee';
import { getServerUrl } from '@/lib/utils';

interface User { id: number; username: string; displayName?: string; avatar?: string; }

interface AuthContextValue {
  user: User | null;
  login: (username: string, password: string, remember?: boolean) => Promise<void>;
  register: (username: string, password: string) => Promise<void>;
  logout: () => void;
  updateProfile: (data: { displayName?: string; avatar?: string }) => Promise<void>;
  changePassword: (currentPassword: string, newPassword: string) => Promise<void>;
  error: string | null;
  clearError: () => void;
  isNewUser: boolean;
  clearNewUserFlag: () => void;
}

const AuthContext = createContext<AuthContextValue | null>(null);

export const AuthProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const [user, setUser] = useState<User | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [isNewUser, setIsNewUser] = useState(false);
  const { send, on, off, isConnected } = useSocket();
  const { generateKeys, hasKeys, publicKey } = useE2EE();
  const autoLoginAttemptedRef = useRef(false);

  const applyProfileJson = (jsonStr: string) => {
    try {
      const profile = JSON.parse(jsonStr);
      setUser(prev => prev ? { ...prev, displayName: profile.display_name, avatar: getServerUrl(profile.avatar_url) } : prev);
    } catch (e) {}
  };

  useEffect(() => {
    if (!isConnected || autoLoginAttemptedRef.current) return;
    const savedUsername = localStorage.getItem('saved_username');
    const savedPassword = localStorage.getItem('saved_password');
    if (savedUsername && savedPassword) {
      autoLoginAttemptedRef.current = true;
      login(savedUsername, savedPassword, true).catch(() => {
        localStorage.removeItem('saved_username');
        localStorage.removeItem('saved_password');
      });
    }
  }, [isConnected]);

  useEffect(() => {
    const handleProfile = (payload: string) => { if (payload.startsWith('{')) applyProfileJson(payload); };
    const handleBye = () => setUser(null);

    on('PROFILE', handleProfile);
    on('BYE', handleBye);

    return () => { off('PROFILE', handleProfile); off('BYE', handleBye); };
  }, [on, off]);

  const login = (username: string, password: string, remember = true): Promise<void> => {
    return new Promise((resolve, reject) => {
      const handleOk = (payload: string) => {
        if (/^\d+$/.test(payload)) {
          const uid = parseInt(payload, 10);
          setUser({ id: uid, username });
          localStorage.setItem('current_user_id', uid.toString());
          if (remember) {
            localStorage.setItem('saved_username', username);
            localStorage.setItem('saved_password', password);
          }
          send('GET_PROFILE');
          e2ee.init().then(() => {
            if (!e2ee.hasKeys()) {
              const keys = e2ee.generateAndSaveKeyPair();
              send(`UPDATE_PUBLIC_KEY ${keys.publicKey}`);
            } else send(`UPDATE_PUBLIC_KEY ${e2ee.getPublicKey()}`);
          });
          cleanup();
          resolve();
        }
      };

      const handleError = (payload: string) => {
        setError(payload);
        cleanup();
        reject(new Error(payload));
      };

      const cleanup = () => { off('OK', handleOk); off('ERROR', handleError); };

      on('OK', handleOk);
      on('ERROR', handleError);
      send(`LOGIN ${username} ${password}`);
    });
  };

  const register = (username: string, password: string): Promise<void> => {
    return new Promise(async (resolve, reject) => {
      let pubKey = publicKey;
      if (!hasKeys) { const keys = await generateKeys(); pubKey = keys.publicKey; }

      const handleOk = () => {
        setIsNewUser(true);
        cleanup();
        login(username, password, false).then(resolve).catch(reject);
      };

      const handleError = (payload: string) => {
        setError(payload);
        cleanup();
        reject(new Error(payload));
      };

      const cleanup = () => { off('OK', handleOk); off('ERROR', handleError); };

      on('OK', handleOk);
      on('ERROR', handleError);
      send(`REGISTER ${username} ${password} ${pubKey}`);
    });
  };

  const logout = () => { 
    localStorage.removeItem('saved_username');
    localStorage.removeItem('saved_password');
    localStorage.removeItem('current_user_id');
    
    const keysToRemove = [];
    for (let i = 0; i < localStorage.length; i++) {
        const key = localStorage.key(i);
        if (key && (key.startsWith('plaintext_') || key.startsWith('meta_'))) {
            keysToRemove.push(key);
        }
    }
    keysToRemove.forEach(k => localStorage.removeItem(k));

    send('LOGOUT'); 
    setUser(null); 
  };
  
  const updateProfile = async (data: { displayName?: string; avatar?: string }) => {
    const parts = ['UPDATE_PROFILE'];
    if (data.displayName) parts.push(`DISPLAY_NAME "${data.displayName}"`);
    if (data.avatar) parts.push(`AVATAR "${data.avatar}"`);
    send(parts.join(' '));
  };

  const changePassword = async (curr: string, next: string) => send(`CHANGE_PASSWORD ${curr} ${next}`);
  const clearError = () => setError(null);
  const clearNewUserFlag = () => setIsNewUser(false);

  return (
    <AuthContext.Provider value={{ user, login, register, logout, updateProfile, changePassword, error, clearError, isNewUser, clearNewUserFlag }}>
      {children}
    </AuthContext.Provider>
  );
};

export const useAuth = () => {
  const ctx = useContext(AuthContext);
  if (!ctx) throw new Error('useAuth must be used within AuthProvider');
  return ctx;
};