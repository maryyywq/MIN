import type { KeyPair } from './crypto';

/**
 * Stores identity keys in IndexedDB, encrypted with a non-extractable AES key. Scripts can use
 * that key but cannot read it, so private keys never lie in storage in the clear.
 * This does not protect from malicious code running on this very page.
 */
const DB_NAME = 'min-keys';
const STORE = 'keys';
const WRAPPING_KEY = 'wrapping-key';
const identityKey = (username: string) => `identity:${username}`;

interface StoredIdentity {
  publicKey: string;
  iv: Uint8Array<ArrayBuffer>;
  encryptedPrivateKey: ArrayBuffer;
}

function request<T>(req: IDBRequest<T>): Promise<T> {
  return new Promise((resolve, reject) => {
    req.onsuccess = () => resolve(req.result);
    req.onerror = () => reject(req.error);
  });
}

async function withStore<T>(mode: IDBTransactionMode, action: (store: IDBObjectStore) => IDBRequest<T>): Promise<T> {
  const open = indexedDB.open(DB_NAME, 1);
  open.onupgradeneeded = () => open.result.createObjectStore(STORE);
  const db = await request(open);
  try {
    return await request(action(db.transaction(STORE, mode).objectStore(STORE)));
  } finally {
    db.close();
  }
}

async function getWrappingKey(): Promise<CryptoKey> {
  const existing = await withStore<CryptoKey | undefined>('readonly', store => store.get(WRAPPING_KEY));
  if (existing) return existing;
  const created = await crypto.subtle.generateKey({ name: 'AES-GCM', length: 256 }, false, ['encrypt', 'decrypt']);
  try {
    // add() fails if another tab has just stored its own key; then we use that one.
    await withStore('readwrite', store => store.add(created, WRAPPING_KEY));
    return created;
  } catch {
    return withStore<CryptoKey>('readonly', store => store.get(WRAPPING_KEY));
  }
}

export async function saveIdentity(username: string, keys: KeyPair): Promise<void> {
  const iv = crypto.getRandomValues(new Uint8Array(12));
  const encryptedPrivateKey = await crypto.subtle.encrypt(
    { name: 'AES-GCM', iv }, await getWrappingKey(), new TextEncoder().encode(keys.privateKey));
  const record: StoredIdentity = { publicKey: keys.publicKey, iv, encryptedPrivateKey };
  await withStore('readwrite', store => store.put(record, identityKey(username)));
}

/**
 * Finds the pair with this public key. All accounts of the browser are searched:
 * before version 1.1 they shared one pair.
 */
export async function findIdentity(publicKey: string): Promise<KeyPair | null> {
  const records = await withStore<(StoredIdentity | CryptoKey)[]>('readonly', store => store.getAll());
  const record = records.find((r): r is StoredIdentity => 'publicKey' in r && r.publicKey === publicKey);
  if (!record) return null;
  const privateKey = await crypto.subtle.decrypt(
    { name: 'AES-GCM', iv: record.iv }, await getWrappingKey(), record.encryptedPrivateKey);
  return { publicKey: record.publicKey, privateKey: new TextDecoder().decode(privateKey) };
}

// --- Keys of other people ---

/** All keys the user has trusted for each contact, the current one last. */
type PinnedKeys = Record<string, string[]>;
const pinnedKey = (me: string) => `pinned_keys:${me}`;

function loadAllPinnedKeys(me: string): PinnedKeys {
  return JSON.parse(localStorage.getItem(pinnedKey(me)) ?? '{}');
}

/** The first key seen is trusted; a different one later means a new device or an attack. */
export const loadPinnedKeys = (me: string, username: string): string[] => loadAllPinnedKeys(me)[username] ?? [];

export function pinKey(me: string, username: string, publicKey: string): void {
  localStorage.setItem(pinnedKey(me), JSON.stringify({
    ...loadAllPinnedKeys(me),
    [username]: [...loadPinnedKeys(me, username).filter(key => key !== publicKey), publicKey],
  }));
}

// --- Data left by versions before 1.1 ---

/** Versions before 1.1 kept one unencrypted key pair for all accounts of the browser. */
export function loadLegacyIdentity(): KeyPair | null {
  const publicKey = localStorage.getItem('e2ee_public_key');
  const privateKey = localStorage.getItem('e2ee_private_key');
  return publicKey && privateKey ? { publicKey, privateKey } : null;
}

export function removeLegacyIdentity(): void {
  localStorage.removeItem('e2ee_public_key');
  localStorage.removeItem('e2ee_private_key');
}

/** Deletes the password, group keys and message texts that old versions stored in the clear. */
export function removeLegacySecrets(): void {
  const names = ['saved_username', 'saved_password', 'current_user_id', 'groupKeys'];
  Object.keys(localStorage)
    .filter(key => names.includes(key) || key.startsWith('plaintext_') || key.startsWith('meta_'))
    .forEach(key => localStorage.removeItem(key));
}
