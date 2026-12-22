import React, { createContext, useCallback, useContext, useEffect, useMemo, useState } from 'react';
import { getServerUrl } from '@/lib/utils';
import { cryptoReady, generateKeyPair } from '@/services/crypto';
import { removeLegacySecrets, saveIdentity } from '@/services/keyStore';
import { encodeArg, parseJson } from '@/utils/protocol';
import { useSocket } from './SocketContext';

const TOKEN_KEY = 'session_token';

interface User {
  id: number;
  username: string;
  displayName?: string;
  avatar?: string;
}

interface AuthContextValue {
  user: User | null;
  /** Grows each time the server accepts us, including after a reconnect: a signal to refetch data. */
  session: number;
  /** A saved session is being resumed. */
  isRestoring: boolean;
  login: (username: string, password: string) => Promise<void>;
  register: (username: string, password: string) => Promise<void>;
  logout: () => void;
  updateProfile: (data: { displayName: string; avatarData?: string }) => Promise<void>;
  changePassword: (current: string, next: string) => Promise<void>;
}

const AuthContext = createContext<AuthContextValue | null>(null);

export const AuthProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const [user, setUser] = useState<User | null>(null);
  const [session, setSession] = useState(0);
  const [isRestoring, setIsRestoring] = useState(() => localStorage.getItem(TOKEN_KEY) !== null);
  const { send, on, request, isConnected } = useSocket();

  const forgetUser = useCallback(() => {
    localStorage.removeItem(TOKEN_KEY);
    setUser(null);
  }, []);

  useEffect(() => removeLegacySecrets(), []);

  useEffect(() => on('AUTH_OK', payload => {
    const [id, token, ...username] = payload.split(' ');
    localStorage.setItem(TOKEN_KEY, token);
    setUser(prev => prev?.id === Number(id) ? prev : { id: Number(id), username: username.join(' ') });
    setSession(n => n + 1);
    setIsRestoring(false);
    send('GET_PROFILE');
  }), [on, send]);

  useEffect(() => on('PROFILE', payload => {
    const profile = parseJson<{ display_name: string | null; avatar_url: string | null }>(payload);
    if (!profile) return;
    setUser(prev => prev && {
      ...prev,
      displayName: profile.display_name ?? undefined,
      avatar: getServerUrl(profile.avatar_url),
    });
  }), [on]);

  useEffect(() => {
    const token = localStorage.getItem(TOKEN_KEY);
    if (!isConnected || !token) return;
    request(`RESUME ${token}`, 'AUTH_OK', 'AUTH_ERROR').catch((error: Error) => {
      // On a timeout or a lost connection the token is still good: the next reconnect will use it.
      if (error.message === 'Session expired') forgetUser();
      setIsRestoring(false);
    });
  }, [isConnected, request, forgetUser]);

  const login = useCallback(async (username: string, password: string) => {
    await request(`LOGIN ${username} ${encodeArg(password)}`, 'AUTH_OK', 'AUTH_ERROR');
  }, [request]);

  const register = useCallback(async (username: string, password: string) => {
    await cryptoReady;
    const keys = generateKeyPair();
    await request(`REGISTER ${username} ${encodeArg(password)} ${keys.publicKey}`, 'REGISTERED', 'AUTH_ERROR');
    // Only now: a failed attempt must not overwrite the key of an existing account with this name.
    await saveIdentity(username, keys);
    await login(username, password);
  }, [request, login]);

  const logout = useCallback(() => {
    send('LOGOUT');
    forgetUser();
  }, [send, forgetUser]);

  const updateProfile = useCallback(async ({ displayName, avatarData }: { displayName: string; avatarData?: string }) => {
    const avatar = avatarData ? ` AVATAR "${avatarData}"` : '';
    await request(`UPDATE_PROFILE DISPLAY_NAME "${encodeArg(displayName)}"${avatar}`, 'OK', 'ERROR');
    send('GET_PROFILE');
  }, [request, send]);

  const changePassword = useCallback(async (current: string, next: string) => {
    await request(`CHANGE_PASSWORD ${encodeArg(current)} ${encodeArg(next)}`, 'PASSWORD_CHANGED', 'PASSWORD_ERROR');
  }, [request]);

  const value = useMemo(
    () => ({ user, session, isRestoring, login, register, logout, updateProfile, changePassword }),
    [user, session, isRestoring, login, register, logout, updateProfile, changePassword]);
  return <AuthContext.Provider value={value}>{children}</AuthContext.Provider>;
};

export const useAuth = () => {
  const ctx = useContext(AuthContext);
  if (!ctx) throw new Error('useAuth must be used within AuthProvider');
  return ctx;
};
