import 'fake-indexeddb/auto';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import { findIdentity, loadPinnedKeys, pinKey, removeLegacySecrets, saveIdentity } from './keyStore';

/** Object.keys() must list the entries, as it does with the real localStorage. */
function fakeStorage(): Storage {
  const methods = {
    getItem(this: Record<string, string>, key: string) { return Object.hasOwn(this, key) ? this[key] : null; },
    setItem(this: Record<string, string>, key: string, value: string) { this[key] = value; },
    removeItem(this: Record<string, string>, key: string) { delete this[key]; },
  };
  return Object.create(methods);
}

beforeEach(() => vi.stubGlobal('localStorage', fakeStorage()));

describe('identity keys', () => {
  it('are found by the public key', async () => {
    await saveIdentity('alice', { publicKey: 'pubA', privateKey: 'privA' });
    await saveIdentity('bob', { publicKey: 'pubB', privateKey: 'privB' });
    expect(await findIdentity('pubA')).toEqual({ publicKey: 'pubA', privateKey: 'privA' });
    expect(await findIdentity('pubC')).toBeNull();
  });
});

describe('pinned keys', () => {
  it('keep the history of a contact, separately for each account', () => {
    pinKey('alice', 'bob', 'old');
    pinKey('alice', 'bob', 'new');
    expect(loadPinnedKeys('alice', 'bob')).toEqual(['old', 'new']);
    expect(loadPinnedKeys('carol', 'bob')).toEqual([]);
  });
});

describe('removeLegacySecrets', () => {
  it('deletes stored passwords and texts but keeps settings', () => {
    for (const key of ['saved_password', 'plaintext_5', 'meta_6', 'groupKeys', 'theme']) localStorage.setItem(key, 'x');
    removeLegacySecrets();
    expect(Object.keys(localStorage)).toEqual(['theme']);
  });
});
