import React, { createContext, useContext, useRef, useCallback, useEffect, useState } from 'react';
import { useSocket } from './SocketContext';
import { useE2EE } from './E2EEContext';
import sodium from 'libsodium-wrappers';

interface GroupE2EEContextValue {
    getGroupKey: (groupId: number) => Promise<string | null>;
    createAndDistributeGroupKey: (groupId: number, members: string[]) => Promise<string | null>;
    encryptGroupMessage: (groupId: number, plaintext: string) => Promise<string>;
    decryptGroupMessage: (groupId: number, encryptedBase64: string) => Promise<string>;
    saveGroupKeyLocally: (groupId: number, keyBase64: string) => void;
}

const GroupE2EEContext = createContext<GroupE2EEContextValue | null>(null);

export const GroupE2EEProvider: React.FC<{ children: React.ReactNode }> = ({ children }) => {
    const { send, on, off } = useSocket();
    const { getPublicKeyForUser } = useE2EE();
    const groupKeysRef = useRef<Map<number, string>>(new Map());
    const pendingPromises = useRef<Map<number, Promise<string | null>>>(new Map());
    const [sodiumReady, setSodiumReady] = useState(false);

    useEffect(() => {
        sodium.ready.then(() => setSodiumReady(true));
        try {
            const stored = localStorage.getItem('groupKeys');
            if (stored) {
                const parsed = JSON.parse(stored);
                for (const [gidStr, key] of Object.entries(parsed)) {
                    groupKeysRef.current.set(Number(gidStr), key as string);
                }
            }
        } catch (e) {}
    }, []);

    useEffect(() => {
        const handleKeyUpdate = (payload: string) => {
            const gid = parseInt(payload, 10);
            if (!isNaN(gid)) {
                groupKeysRef.current.delete(gid);
                try {
                    const stored = localStorage.getItem('groupKeys');
                    if (stored) {
                        const obj = JSON.parse(stored);
                        delete obj[gid];
                        localStorage.setItem('groupKeys', JSON.stringify(obj));
                    }
                } catch(e) {}
                
                send(`GET_GROUP_KEYS ${gid}`);
            }
        };

        on('GROUP_KEY_UPDATED', handleKeyUpdate);
        return () => off('GROUP_KEY_UPDATED', handleKeyUpdate);
    }, [on, off, send]);

    const saveGroupKeyLocally = useCallback((groupId: number, keyBase64: string) => {
        groupKeysRef.current.set(groupId, keyBase64);
        try {
            const stored = localStorage.getItem('groupKeys');
            const obj = stored ? JSON.parse(stored) : {};
            obj[groupId] = keyBase64;
            localStorage.setItem('groupKeys', JSON.stringify(obj));
        } catch (e) {}
    }, []);

    const getGroupKey = useCallback(async (groupId: number): Promise<string | null> => {
        await sodium.ready;
        if (groupKeysRef.current.has(groupId)) {
            return groupKeysRef.current.get(groupId)!;
        }
        if (pendingPromises.current.has(groupId)) {
            return pendingPromises.current.get(groupId)!;
        }

        const promise = new Promise<string | null>((resolve) => {
            const handler = async (payload: string) => {
                try {
                    if (!payload || payload === '{}' || payload.startsWith('ERROR')) {
                        resolve(null);
                        return;
                    }
                    const keys = JSON.parse(payload);
                    const userIdStr = localStorage.getItem('current_user_id');
                    if (!userIdStr) { resolve(null); return; }
                    
                    const encryptedKey = keys[userIdStr];
                    if (!encryptedKey) { resolve(null); return; }

                    const { e2ee } = await import('@/services/e2ee');
                    await e2ee.init();
                    const privateKey = e2ee.getPrivateKey();
                    const publicKey = e2ee.getPublicKey();

                    if (!privateKey || !publicKey) { resolve(null); return; }

                    const decrypted = sodium.crypto_box_seal_open(
                        sodium.from_base64(encryptedKey),
                        sodium.from_base64(publicKey),
                        sodium.from_base64(privateKey)
                    );
                    
                    const keyBase64 = sodium.to_base64(decrypted);
                    saveGroupKeyLocally(groupId, keyBase64);
                    resolve(keyBase64);
                } catch (error) {
                    resolve(null); 
                } finally {
                    off('GROUP_KEYS', handler);
                    pendingPromises.current.delete(groupId);
                }
            };

            on('GROUP_KEYS', handler);
            send(`GET_GROUP_KEYS ${groupId}`);
            
            setTimeout(() => {
                if (pendingPromises.current.has(groupId)) {
                    off('GROUP_KEYS', handler);
                    pendingPromises.current.delete(groupId);
                    resolve(null);
                }
            }, 5000);
        });

        pendingPromises.current.set(groupId, promise);
        return promise;
    }, [send, on, off, saveGroupKeyLocally]);

    const createAndDistributeGroupKey = useCallback(async (groupId: number, usernames: string[]): Promise<string | null> => {
        await sodium.ready;
        const keyBytes = sodium.crypto_secretbox_keygen();
        const keyBase64 = sodium.to_base64(keyBytes);
        saveGroupKeyLocally(groupId, keyBase64);

        for (const username of usernames) {
            const pubKeyBase64 = await getPublicKeyForUser(username);
            if (!pubKeyBase64) continue;

            const pubKeyBytes = sodium.from_base64(pubKeyBase64);
            const encrypted = sodium.crypto_box_seal(keyBytes, pubKeyBytes);
            const encKeyBase64 = sodium.to_base64(encrypted);
            send(`ADD_GROUP_MEMBER ${groupId} ${username} ${encKeyBase64}`);
        }
        return keyBase64;
    }, [send, getPublicKeyForUser, saveGroupKeyLocally]);

    const encryptGroupMessage = useCallback(async (groupId: number, plaintext: string): Promise<string> => {
        await sodium.ready;
        const key = await getGroupKey(groupId);
        if (!key) throw new Error('No group key');
        
        const keyBytes = sodium.from_base64(key);
        const nonce = sodium.randombytes_buf(sodium.crypto_secretbox_NONCEBYTES);
        const ciphertext = sodium.crypto_secretbox_easy(plaintext, nonce, keyBytes);
        const combined = new Uint8Array(nonce.length + ciphertext.length);
        combined.set(nonce, 0);
        combined.set(ciphertext, nonce.length);
        
        return sodium.to_base64(combined);
    }, [getGroupKey]);

    const decryptGroupMessage = useCallback(async (groupId: number, encryptedBase64: string): Promise<string> => {
        await sodium.ready;
        const key = await getGroupKey(groupId);
        
        if (!key) throw new Error('NO_KEY');
        
        try {
            const keyBytes = sodium.from_base64(key);
            const combined = sodium.from_base64(encryptedBase64);
            const nonce = combined.slice(0, sodium.crypto_secretbox_NONCEBYTES);
            const ciphertext = combined.slice(sodium.crypto_secretbox_NONCEBYTES);
            const plain = sodium.crypto_secretbox_open_easy(ciphertext, nonce, keyBytes);
            return sodium.to_string(plain);
        } catch (e) {
            throw new Error('DECRYPT_FAILED');
        }
    }, [getGroupKey]);

    return (
        <GroupE2EEContext.Provider value={{ getGroupKey, createAndDistributeGroupKey, encryptGroupMessage, decryptGroupMessage, saveGroupKeyLocally }}>
            {children}
        </GroupE2EEContext.Provider>
    );
};

export const useGroupE2EE = () => {
    const ctx = useContext(GroupE2EEContext);
    if (!ctx) throw new Error('useGroupE2EE must be used within GroupE2EEProvider');
    return ctx;
};