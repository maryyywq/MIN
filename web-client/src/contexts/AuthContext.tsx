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
  const expectProfileJsonRef = useRef(false);

  const applyProfileJson = (jsonStr: string) => {
    try {
      const profile = JSON.parse(jsonStr);
      console.log('✅ Applying profile:', profile);
      setUser(prev => {
        if (!prev) return prev;
        return {
          ...prev,
          displayName: profile.display_name,
          avatar: profile.avatar_url
        };
      });
    } catch (e) {
      console.error('❌ Failed to parse profile JSON', e);
    }
  };

  // Автоматический вход при наличии сохранённых данных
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

  // Регистрируем обработчики
  useEffect(() => {
    const handleOk = (payload: string) => {
      // Проверяем, является ли payload числом (ID пользователя)
      if (/^\d+$/.test(payload)) {
        const uid = parseInt(payload, 10);
        const username = localStorage.getItem('pending_login') || localStorage.getItem('saved_username');
        const isAutoLogin = localStorage.getItem('auto_login_after_register') === 'true';
        if (username) {
          setUser({ id: uid, username });
          send('GET_PROFILE');
          localStorage.removeItem('pending_login');
          if (!isAutoLogin) toast.success(t('auth.loginSuccess'));
          localStorage.removeItem('auto_login_after_register');

          // Убедимся, что у пользователя есть ключи E2EE
          e2ee.init().then(() => {
            if (!e2ee.hasKeys()) {
              const keys = e2ee.generateAndSaveKeyPair();
              send(`UPDATE_PUBLIC_KEY ${keys.publicKey}`);
            } else {
              // Ключи уже есть, можно обновить на сервере (опционально)
              send(`UPDATE_PUBLIC_KEY ${e2ee.getPublicKey()}`);
            }
          });
        }
        setError(null);
      } else if (payload.startsWith('Login successful')) {
        // Обратная совместимость со старым форматом (без ID)
        const username = localStorage.getItem('pending_login') || localStorage.getItem('saved_username');
        const isAutoLogin = localStorage.getItem('auto_login_after_register') === 'true';
        if (username) {
          setUser({ id: 0, username }); // ID неизвестен
          send('GET_PROFILE');
          localStorage.removeItem('pending_login');
          if (!isAutoLogin) toast.success(t('auth.loginSuccess'));
          localStorage.removeItem('auto_login_after_register');
        }
        setError(null);
      } else if (payload.startsWith('Registration successful')) {
        setError(null);
        toast.success(t('auth.registerSuccess'));
        localStorage.setItem('auto_login_after_register', 'true');
        const pendingUsername = localStorage.getItem('pending_register_username');
        const pendingPassword = localStorage.getItem('pending_register_password');
        if (pendingUsername && pendingPassword) {
          localStorage.setItem('pending_login', pendingUsername);
          send(`LOGIN ${pendingUsername} ${pendingPassword}`);
          localStorage.removeItem('pending_register_username');
          localStorage.removeItem('pending_register_password');
          setIsNewUser(true);
        }
      } else if (payload.startsWith('Profile updated')) {
        send('GET_PROFILE');
      } else if (payload.startsWith('Password changed')) {
        toast.success(t('profile.passwordChanged'));
      }
    };

    const handleProfile = (payload: string) => {
      console.log('🔍 PROFILE received:', payload);
      if (payload.startsWith('{')) {
        applyProfileJson(payload);
      }
    };

    const handleError = (payload: string) => {
      if (!payload.includes('Invalid credentials') && !payload.includes('already exists')) {
        toast.error(payload);
      }
      setError(payload);
    };

    const handleJson = (_: string, multiline?: string) => {
      const jsonStr = multiline || '';
      if (expectProfileJsonRef.current) {
        applyProfileJson(jsonStr);
        expectProfileJsonRef.current = false;
      } else if (jsonStr.includes('display_name') || jsonStr.includes('avatar_url')) {
        applyProfileJson(jsonStr);
      }
    };

    on('OK', handleOk);
    on('PROFILE', handleProfile);
    on('ERROR', handleError);
    on('JSON', handleJson);
    on('BYE', () => setUser(null));

    return () => {
      off('OK');
      off('PROFILE');
      off('ERROR');
      off('JSON');
      off('BYE');
    };
  }, [on, off, t, send]);

  const login = async (username: string, password: string, remember = true) => {
    if (!isConnected) throw new Error('Not connected');
    localStorage.setItem('pending_login', username);
    if (remember) {
      localStorage.setItem('saved_username', username);
      localStorage.setItem('saved_password', password);
    } else {
      localStorage.removeItem('saved_username');
      localStorage.removeItem('saved_password');
    }
    send(`LOGIN ${username} ${password}`);
  };

  const register = async (username: string, password: string) => {
    if (!isConnected) throw new Error('Not connected');
    let pubKey = publicKey;
    if (!hasKeys) {
      const keys = await generateKeys();
      pubKey = keys.publicKey;
    }
    localStorage.setItem('pending_register_username', username);
    localStorage.setItem('pending_register_password', password);
    send(`REGISTER ${username} ${password} ${pubKey}`);
  };

  const logout = () => {
    send('LOGOUT');
    setUser(null);
    localStorage.removeItem('saved_username');
    localStorage.removeItem('saved_password');
  };

  const updateProfile = async (data: { displayName?: string; avatar?: string }) => {
    if (!isConnected) throw new Error('Not connected');
    const parts = ['UPDATE_PROFILE'];
    if (data.displayName) parts.push(`DISPLAY_NAME "${data.displayName}"`);
    if (data.avatar) parts.push(`AVATAR "${data.avatar}"`);
    send(parts.join(' '));
  };

  const changePassword = async (currentPassword: string, newPassword: string) => {
    if (!isConnected) throw new Error('Not connected');
    send(`CHANGE_PASSWORD ${currentPassword} ${newPassword}`);
  };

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