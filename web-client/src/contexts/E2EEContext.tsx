import React, { createContext, useCallback, useContext, useEffect, useMemo, useRef, useState } from 'react';
import {
  cryptoReady, decryptWith, encryptFor, generateKeyPair, keyPairFromPrivateKey, type KeyPair,
} from '@/services/crypto';
import {
  findIdentity, loadLegacyIdentity, loadPinnedKeys, pinKey, removeLegacyIdentity, saveIdentity,
} from '@/services/keyStore';
import { useAuth } from './AuthContext';
import { useSocket } from './SocketContext';

const KEY_TIMEOUT_MS = 5000;

/** The contact's key differs from the one seen before; encrypting is blocked until the user accepts it. */
export class KeyChangedError extends Error {
  readonly username: string;

  constructor(username: string) {
    super(`The encryption key of ${username} has changed`);
    this.username = username;
  }
}

interface E2EEContextValue {
  /** null while loading and when this device does not have the account's key. */
  identity: KeyPair | null;
  /** The account has a key, but this device does not: it must be restored or replaced. */
  isIdentityMissing: boolean;
  restoreIdentity: (recoveryKey: string) => Promise<boolean>;
  resetIdentity: () => Promise<void>;
  /** Checks that the account's key was not replaced on another device; if it was, asks for the new one. */
  confirmIdentity: () => Promise<boolean>;

  /** Contacts whose new key is waiting for the user's confirmation. */
  changedContacts: ReadonlySet<string>;
  acceptContactKey: (username: string) => void;
  /** Asks the server for the key again, to notice that it has changed. */
  refreshContactKey: (username: string) => Promise<string | null>;
  /** The trusted key of a contact, or null if they have none. Throws KeyChangedError. */
  getContactKey: (username: string) => Promise<string | null>;

  /** Both resolve to a synchronous function bound to the keys of that chat. */
  encryptForContact: (username: string) => Promise<(text: string) => string>;
  decryptForContact: (username: string) => Promise<(encrypted: string) => string>;
}

const E2EEContext = createContext<E2EEContextValue | null>(null);

/** Holds the keys of one account: give it a new key when the user changes. */
export const E2EEProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const { user, session } = useAuth();
  const { send, on } = useSocket();
  const username = user?.username;
  const [identity, setIdentity] = useState<KeyPair | null>(null);
  const [accountKey, setAccountKey] = useState<string | null>(null);
  const [isIdentityMissing, setIsIdentityMissing] = useState(false);
  const [changedContacts, setChangedContacts] = useState<ReadonlySet<string>>(new Set());

  const serverKeys = useRef(new Map<string, string | null>());
  const pending = useRef(new Map<string, { promise: Promise<string | null>; resolve: (key: string | null) => void }>());

  useEffect(() => on('PUBLIC_KEY', payload => {
    const space = payload.lastIndexOf(' ');
    const key = payload.slice(space + 1);
    pending.current.get(payload.slice(0, space))?.resolve(key === 'NONE' ? null : key);
  }), [on]);

  /** Parallel calls for one user share a single request. */
  const fetchKey = useCallback((name: string): Promise<string | null> => {
    const current = pending.current.get(name);
    if (current) return current.promise;

    let resolve!: (key: string | null) => void;
    const promise = new Promise<string | null>((done, fail) => {
      const timer = setTimeout(() => {
        pending.current.delete(name);
        fail(new Error('Timeout'));
      }, KEY_TIMEOUT_MS);
      resolve = key => {
        clearTimeout(timer);
        pending.current.delete(name);
        serverKeys.current.set(name, key);
        done(key);
      };
    });
    pending.current.set(name, { promise, resolve });
    send(`GET_PUBLIC_KEY ${name}`);
    return promise;
  }, [send]);

  // --- Own identity ---

  const applyIdentity = useCallback((keys: KeyPair | null) => {
    setIdentity(keys);
    setIsIdentityMissing(!keys);
  }, []);

  // Runs after every sign-in: the key may have been replaced from another device meanwhile.
  useEffect(() => {
    let cancelled = false;
    const load = async (name: string) => {
      await cryptoReady;
      const published = await fetchKey(name);
      let keys: KeyPair | null;
      if (published) {
        keys = await findIdentity(published);
        const legacy = loadLegacyIdentity();
        if (!keys && legacy?.publicKey === published) {
          await saveIdentity(name, legacy);
          removeLegacyIdentity();
          keys = legacy;
        }
      } else {
        keys = generateKeyPair();
        await saveIdentity(name, keys);
        send(`UPDATE_PUBLIC_KEY ${keys.publicKey}`);
      }
      if (cancelled) return;
      setAccountKey(published);
      applyIdentity(keys);
    };
    if (username) load(username).catch(error => console.error('Cannot load encryption keys', error));
    return () => { cancelled = true; };
  }, [username, session, fetchKey, send, applyIdentity]);

  const restoreIdentity = useCallback(async (recoveryKey: string) => {
    if (!username) return false;
    let keys: KeyPair;
    try {
      keys = keyPairFromPrivateKey(recoveryKey);
    } catch {
      return false;
    }
    if (keys.publicKey !== accountKey) return false;
    await saveIdentity(username, keys);
    applyIdentity(keys);
    return true;
  }, [username, accountKey, applyIdentity]);

  const resetIdentity = useCallback(async () => {
    if (!username) return;
    const keys = generateKeyPair();
    await saveIdentity(username, keys);
    send(`UPDATE_PUBLIC_KEY ${keys.publicKey}`);
    applyIdentity(keys);
  }, [username, send, applyIdentity]);

  const confirmIdentity = useCallback(async () => {
    if (!username || !identity) return false;
    const published = await fetchKey(username);
    if (published === identity.publicKey) return true;
    setAccountKey(published);
    applyIdentity(null);
    return false;
  }, [username, identity, fetchKey, applyIdentity]);

  // --- Keys of contacts ---

  const setChanged = useCallback((name: string, changed: boolean) => {
    setChangedContacts(prev => {
      if (prev.has(name) === changed) return prev;
      const next = new Set(prev);
      if (changed) next.add(name);
      else next.delete(name);
      return next;
    });
  }, []);

  /** Compares the server's key with the pinned one; the first key is trusted and pinned. */
  const verifyKey = useCallback((name: string, key: string | null) => {
    if (!username || !key) return;
    const pinned = loadPinnedKeys(username, name).at(-1);
    if (!pinned) pinKey(username, name, key);
    setChanged(name, !!pinned && pinned !== key);
  }, [username, setChanged]);

  const refreshContactKey = useCallback(async (name: string) => {
    const key = await fetchKey(name);
    verifyKey(name, key);
    return key;
  }, [fetchKey, verifyKey]);

  const acceptContactKey = useCallback((name: string) => {
    const key = serverKeys.current.get(name);
    if (!username || !key) return;
    pinKey(username, name, key);
    setChanged(name, false);
  }, [username, setChanged]);

  const getContactKey = useCallback(async (name: string) => {
    if (name === username) return identity?.publicKey ?? null;
    const key = serverKeys.current.get(name) ?? await refreshContactKey(name);
    if (key && username && loadPinnedKeys(username, name).at(-1) !== key) throw new KeyChangedError(name);
    return key;
  }, [username, identity, refreshContactKey]);

  const encryptForContact = useCallback(async (name: string) => {
    const key = await getContactKey(name);
    if (!key || !identity) throw new Error('No encryption key');
    return (text: string) => encryptFor(text, key, identity.privateKey);
  }, [getContactKey, identity]);

  const decryptForContact = useCallback(async (name: string) => {
    if (!serverKeys.current.has(name)) await refreshContactKey(name);
    // Pinned keys, not the server's: a replaced key must not make forged messages look genuine.
    // Earlier keys are needed for messages sent before the contact changed the key.
    const newestFirst = username ? loadPinnedKeys(username, name).reverse() : [];
    if (!newestFirst.length || !identity) throw new Error('No encryption key');
    return (encrypted: string) => {
      for (const key of newestFirst) {
        try {
          return decryptWith(encrypted, key, identity.privateKey);
        } catch {
          // Try an earlier key.
        }
      }
      throw new Error('No suitable key');
    };
  }, [username, identity, refreshContactKey]);

  const value = useMemo(() => ({
    identity, isIdentityMissing, restoreIdentity, resetIdentity, confirmIdentity,
    changedContacts, acceptContactKey, refreshContactKey, getContactKey, encryptForContact, decryptForContact,
  }), [identity, isIdentityMissing, restoreIdentity, resetIdentity, confirmIdentity,
    changedContacts, acceptContactKey, refreshContactKey, getContactKey, encryptForContact, decryptForContact]);
  return <E2EEContext.Provider value={value}>{children}</E2EEContext.Provider>;
};

export const useE2EE = () => {
  const ctx = useContext(E2EEContext);
  if (!ctx) throw new Error('useE2EE must be used within E2EEProvider');
  return ctx;
};
