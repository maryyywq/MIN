import React, { createContext, useContext, useState, useEffect, useRef } from 'react';
import { useSocket } from './SocketContext';
import { useE2EE } from './E2EEContext';
import { e2ee } from '@/services/e2ee';
import toast from 'react-hot-toast';
import { useLanguage } from '@/i18n/LanguageContext';

interface User {
  id: number;
  username: string;
  displayName?: string;
  avatar?: string;
}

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
  const { t } = useLanguage();
  const { generateKeys, hasKeys, publicKey } = useE2EE();
  const autoLoginAttemptedRef = useRef(false);

  const applyProfileJson = (jsonStr: string) => {
    try {
      const profile = JSON.parse(jsonStr);
      setUser(prev => {
        if (!prev) return prev;
        return {
          ...prev,
          displayName: profile.display_name,
          avatar: profile.avatar_url
        };
      });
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
    const handleOk = (payload: string) => {
      if (/^\d+$/.test(payload)) {
        const uid = parseInt(payload, 10);
        const username = localStorage.getItem('pending_login') || localStorage.getItem('saved_username');
        if (username) {
          setUser({ id: uid, username });
          localStorage.setItem('current_user_id', uid.toString());
          send('GET_PROFILE');
          localStorage.removeItem('pending_login');
          e2ee.init().then(() => {
            if (!e2ee.hasKeys()) {
              const keys = e2ee.generateAndSaveKeyPair();
              send(`UPDATE_PUBLIC_KEY ${keys.publicKey}`);
            } else {
              send(`UPDATE_PUBLIC_KEY ${e2ee.getPublicKey()}`);
            }
          });
        }
        setError(null);
      } else if (payload.startsWith('Registration successful')) {
        const pendingUsername = localStorage.getItem('pending_register_username');
        const pendingPassword = localStorage.getItem('pending_register_password');
        if (pendingUsername && pendingPassword) {
          localStorage.setItem('pending_login', pendingUsername);
          send(`LOGIN ${pendingUsername} ${pendingPassword}`);
          setIsNewUser(true);
        }
      } else if (payload.startsWith('Profile updated')) {
        send('GET_PROFILE');
      }
    };

    const handleProfile = (payload: string) => {
      if (payload.startsWith('{')) applyProfileJson(payload);
    };

    on('OK', handleOk);
    on('PROFILE', handleProfile);
    on('BYE', () => setUser(null));

    return () => {
      off('OK'); off('PROFILE'); off('BYE');
    };
  }, [on, off, send]);

  const login = async (username: string, password: string, remember = true) => {
    localStorage.setItem('pending_login', username);
    if (remember) {
      localStorage.setItem('saved_username', username);
      localStorage.setItem('saved_password', password);
    }
    send(`LOGIN ${username} ${password}`);
  };

  const register = async (username: string, password: string) => {
    let pubKey = publicKey;
    if (!hasKeys) {
      const keys = await generateKeys();
      pubKey = keys.publicKey;
    }
    localStorage.setItem('pending_register_username', username);
    localStorage.setItem('pending_register_password', password);
    send(`REGISTER ${username} ${password} ${pubKey}`);
  };

  const logout = () => { send('LOGOUT'); setUser(null); };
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