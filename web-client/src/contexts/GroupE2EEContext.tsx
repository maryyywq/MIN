import React, { createContext, useCallback, useContext, useEffect, useMemo, useRef } from 'react';
import toast from 'react-hot-toast';
import { useLanguage } from '@/i18n/LanguageContext';
import {
  decryptWithGroupKey, encryptWithGroupKey, generateGroupKey, openGroupKey, sealGroupKey,
} from '@/services/crypto';
import type { GroupMember } from '@/types';
import { parseJson } from '@/utils/protocol';
import { KeyChangedError, useE2EE } from './E2EEContext';
import { useSocket } from './SocketContext';

const KEY_TIMEOUT_MS = 5000;

interface GroupKeysReply {
  group_id: number;
  /** Version of the key that new messages must use. */
  version: number;
  /** The set of members or their keys changed, so an admin has to rotate the group key. */
  stale: boolean;
  role: 'admin' | 'member';
  /** Sealed keys by version. Old versions are needed to read old messages. */
  keys: Record<string, string>;
}

interface GroupKeys {
  version: number;
  byVersion: Map<number, string>;
}

interface GroupE2EEContextValue {
  /** Creates the first key of a new group and adds its members, the creator included. */
  setUpGroup: (groupId: number, usernames: string[]) => Promise<void>;
  addMember: (groupId: number, username: string) => Promise<void>;
  /** Both resolve to a synchronous function bound to the keys of that group. */
  encryptForGroup: (groupId: number) => Promise<(text: string) => string>;
  decryptForGroup: (groupId: number) => Promise<(encrypted: string) => string>;
}

const GroupE2EEContext = createContext<GroupE2EEContextValue | null>(null);

export const GroupE2EEProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
  const { send, on, request } = useSocket();
  const { identity, confirmIdentity, getContactKey } = useE2EE();
  const { t } = useLanguage();
  const cache = useRef(new Map<number, Promise<GroupKeys>>());
  const waiting = useRef(new Map<number, (keys: GroupKeys) => void>());
  const rotating = useRef(new Set<number>());

  // Group keys live only in memory: they are always available from the server in sealed form.
  useEffect(() => {
    cache.current.clear();
    rotating.current.clear();
  }, [identity]);

  useEffect(() => on('GROUP_KEYS', payload => {
    const reply = parseJson<GroupKeysReply>(payload);
    if (!reply?.group_id || !identity) return;

    const byVersion = new Map<number, string>();
    for (const [version, sealed] of Object.entries(reply.keys)) {
      try {
        byVersion.set(Number(version), openGroupKey(sealed, identity));
      } catch {
        console.warn(`Cannot open key ${version} of group ${reply.group_id}`);
      }
    }
    const keys = { version: reply.version, byVersion };
    cache.current.set(reply.group_id, Promise.resolve(keys));
    waiting.current.get(reply.group_id)?.(keys);
    waiting.current.delete(reply.group_id);

    if (reply.stale && reply.role === 'admin' && !rotating.current.has(reply.group_id)) {
      rotating.current.add(reply.group_id);
      send(`GET_GROUP_MEMBERS ${reply.group_id}`);
    }
  }), [on, send, identity]);

  // Second step of a rotation: the list of members has arrived.
  useEffect(() => on('GROUP_MEMBERS', payload => {
    const reply = parseJson<{ group_id: number; members: GroupMember[] }>(payload);
    if (!reply || !rotating.current.has(reply.group_id)) return;

    const rotate = async () => {
      const current = await cache.current.get(reply.group_id);
      // A device with a replaced key would seal the group key for its owner with that old key.
      if (!current || !await confirmIdentity()) return;
      const groupKey = generateGroupKey();
      const sealed = await Promise.all(reply.members.map(async ({ username }) => {
        const publicKey = await getContactKey(username);
        if (!publicKey) throw new Error(`${username} has no encryption key`);
        return `${username} ${sealGroupKey(groupKey, publicKey)}`;
      }));
      send(`ROTATE_GROUP_KEY ${reply.group_id} ${current.version + 1} ${sealed.join(' ')}`);
    };
    rotate()
      .catch(error => {
        if (error instanceof KeyChangedError) toast.error(`${error.username}: ${t('security.keyChanged')}`);
        else console.error('Cannot rotate the group key', error);
      })
      .finally(() => rotating.current.delete(reply.group_id));
  }), [on, send, confirmIdentity, getContactKey, t]);

  const requestKeys = useCallback((groupId: number): Promise<GroupKeys> => {
    const promise = new Promise<GroupKeys>((resolve, reject) => {
      const timer = setTimeout(() => {
        waiting.current.delete(groupId);
        cache.current.delete(groupId);
        reject(new Error('Timeout'));
      }, KEY_TIMEOUT_MS);
      waiting.current.set(groupId, keys => {
        clearTimeout(timer);
        resolve(keys);
      });
    });
    cache.current.set(groupId, promise);
    send(`GET_GROUP_KEYS ${groupId}`);
    return promise;
  }, [send]);

  const getKeys = useCallback(
    (groupId: number) => cache.current.get(groupId) ?? requestKeys(groupId), [requestKeys]);

  useEffect(() => on('GROUP_KEY_UPDATED', payload => {
    // A request already under way will get the fresh keys anyway.
    if (!waiting.current.has(Number(payload))) requestKeys(Number(payload)).catch(() => undefined);
  }), [on, requestKeys]);

  const sendInvitation = useCallback(async (groupId: number, username: string, version: number, groupKey: string) => {
    const publicKey = await getContactKey(username);
    if (!publicKey) throw new Error(`${username} has no encryption key`);
    await request(`ADD_GROUP_MEMBER ${groupId} ${username} ${version} ${sealGroupKey(groupKey, publicKey)}`, 'OK', 'ERROR');
  }, [request, getContactKey]);

  const setUpGroup = useCallback(async (groupId: number, usernames: string[]) => {
    const groupKey = generateGroupKey();
    cache.current.set(groupId, Promise.resolve({ version: 1, byVersion: new Map([[1, groupKey]]) }));
    for (const username of usernames) await sendInvitation(groupId, username, 1, groupKey);
  }, [sendInvitation]);

  const addMember = useCallback(async (groupId: number, username: string) => {
    const { version, byVersion } = await getKeys(groupId);
    const groupKey = byVersion.get(version);
    if (!groupKey) throw new Error('No group key');
    await sendInvitation(groupId, username, version, groupKey);
  }, [getKeys, sendInvitation]);

  const encryptForGroup = useCallback(async (groupId: number) => {
    const { version, byVersion } = await getKeys(groupId);
    const groupKey = byVersion.get(version);
    if (!groupKey) throw new Error('No group key');
    return (text: string) => encryptWithGroupKey(text, groupKey);
  }, [getKeys]);

  const decryptForGroup = useCallback(async (groupId: number) => {
    const { byVersion } = await getKeys(groupId);
    const newestFirst = [...byVersion].sort(([a], [b]) => b - a).map(([, key]) => key);
    // Messages do not name their key version; decryption is authenticated, so a wrong key just fails.
    return (encrypted: string) => {
      for (const key of newestFirst) {
        try {
          return decryptWithGroupKey(encrypted, key);
        } catch {
          // Try an older key.
        }
      }
      throw new Error('No suitable group key');
    };
  }, [getKeys]);

  const value = useMemo(
    () => ({ setUpGroup, addMember, encryptForGroup, decryptForGroup }),
    [setUpGroup, addMember, encryptForGroup, decryptForGroup]);
  return <GroupE2EEContext.Provider value={value}>{children}</GroupE2EEContext.Provider>;
};

export const useGroupE2EE = () => {
  const ctx = useContext(GroupE2EEContext);
  if (!ctx) throw new Error('useGroupE2EE must be used within GroupE2EEProvider');
  return ctx;
};
