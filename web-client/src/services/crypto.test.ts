import { beforeAll, describe, expect, it } from 'vitest';
import {
  cryptoReady, decryptFile, decryptWith, decryptWithGroupKey, encryptFile, encryptFor, encryptWithGroupKey,
  generateGroupKey, generateKeyPair, keyPairFromPrivateKey, openGroupKey, safetyNumber, sealGroupKey,
} from './crypto';

beforeAll(() => cryptoReady);

describe('private messages', () => {
  it('can be read by both the recipient and the sender', () => {
    const alice = generateKeyPair();
    const bob = generateKeyPair();
    const encrypted = encryptFor('Привет 👋', bob.publicKey, alice.privateKey);
    expect(decryptWith(encrypted, alice.publicKey, bob.privateKey)).toBe('Привет 👋');
    expect(decryptWith(encrypted, bob.publicKey, alice.privateKey)).toBe('Привет 👋');
  });

  it('cannot be read by others or after a change', () => {
    const [alice, bob, eve] = [generateKeyPair(), generateKeyPair(), generateKeyPair()];
    const encrypted = encryptFor('secret', bob.publicKey, alice.privateKey);
    expect(() => decryptWith(encrypted, alice.publicKey, eve.privateKey)).toThrow();
    const tampered = encrypted.slice(0, -4) + (encrypted.endsWith('AAAA') ? 'BBBB' : 'AAAA');
    expect(() => decryptWith(tampered, alice.publicKey, bob.privateKey)).toThrow();
  });
});

describe('group keys', () => {
  it('reach a member in sealed form', () => {
    const member = generateKeyPair();
    const groupKey = generateGroupKey();
    const opened = openGroupKey(sealGroupKey(groupKey, member.publicKey), member);
    expect(decryptWithGroupKey(encryptWithGroupKey('hi', groupKey), opened)).toBe('hi');
  });

  it('do not open messages of another key', () => {
    const encrypted = encryptWithGroupKey('hi', generateGroupKey());
    expect(() => decryptWithGroupKey(encrypted, generateGroupKey())).toThrow();
  });
});

describe('files', () => {
  it('survive encryption', () => {
    const bytes = new Uint8Array([0, 1, 2, 254, 255]);
    expect(decryptFile(encryptFile(bytes))).toEqual(bytes);
  });
});

describe('identity', () => {
  it('is restored from the private key', () => {
    const keys = generateKeyPair();
    expect(keyPairFromPrivateKey(` ${keys.privateKey}\n`)).toEqual(keys);
    expect(() => keyPairFromPrivateKey('not a key')).toThrow();
  });

  it('gives both sides the same safety number', () => {
    const [a, b, c] = [generateKeyPair().publicKey, generateKeyPair().publicKey, generateKeyPair().publicKey];
    expect(safetyNumber(a, b)).toBe(safetyNumber(b, a));
    expect(safetyNumber(a, b)).not.toBe(safetyNumber(a, c));
    expect(safetyNumber(a, b)).toMatch(/^(\d{5} ){9}\d{5}$/);
  });
});
