import React, { createContext, useContext, useState, useEffect } from 'react';
import { useSocket } from './SocketContext';
import { useE2EE } from './E2EEContext';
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
  login: (username: string, password: string) => Promise<void>;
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

  // Флаг ожидания JSON профиля
  const [expectProfileJson, setExpectProfileJson] = useState(false);

  const applyProfileJson = (jsonStr: string) => {
    try {
      const profile = JSON.parse(jsonStr);
      console.log('✅ Applying profile:', profile);
      setUser(prev => prev ? {
        ...prev,
        displayName: profile.display_name,
        avatar: profile.avatar_url
      } : prev);
    } catch (e) {
      console.error('❌ Failed to parse profile JSON', e);
    }
  };

  useEffect(() => {
    const handleOk = (payload: string) => {
      if (payload.startsWith('Login successful')) {
        const username = localStorage.getItem('pending_login');
        const isAutoLogin = localStorage.getItem('auto_login_after_register') === 'true';
        
        if (username) {
          send('GET_PROFILE');
          setUser({ id: 0, username });
          localStorage.removeItem('pending_login');
          
          if (!isAutoLogin) {
            toast.success(t('auth.loginSuccess'));
          }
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
      if (payload.startsWith('Profile data')) {
        setExpectProfileJson(true);
      } else {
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
      console.log('🔍 JSON received, expectProfile:', expectProfileJson, jsonStr.substring(0, 100));
      if (expectProfileJson) {
        applyProfileJson(jsonStr);
        setExpectProfileJson(false);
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
  }, [on, off, t, send, expectProfileJson]);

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

  const login = async (username: string, password: string) => {
    if (!isConnected) throw new Error('Not connected');
    localStorage.setItem('pending_login', username);
    send(`LOGIN ${username} ${password}`);
  };

  const logout = () => {
    send('LOGOUT');
    setUser(null);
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
    <AuthContext.Provider value={{ 
      user, login, register, logout, updateProfile, changePassword, 
      error, clearError, isNewUser, clearNewUserFlag 
    }}>
      {children}
    </AuthContext.Provider>
  );
};

export const useAuth = () => {
  const ctx = useContext(AuthContext);
  if (!ctx) throw new Error('useAuth must be used within AuthProvider');
  return ctx;
};