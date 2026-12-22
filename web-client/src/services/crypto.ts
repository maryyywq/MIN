import sodium from 'libsodium-wrappers';

/** Keys and ciphertexts are strings in libsodium's default (URL-safe) Base64. */
export interface KeyPair {
  publicKey: string;
  privateKey: string;
}

export const cryptoReady = sodium.ready;

function join(nonce: Uint8Array, ciphertext: Uint8Array): string {
  const combined = new Uint8Array(nonce.length + ciphertext.length);
  combined.set(nonce);
  combined.set(ciphertext, nonce.length);
  return sodium.to_base64(combined);
}

function split(encoded: string, nonceLength: number): [nonce: Uint8Array, ciphertext: Uint8Array] {
  const combined = sodium.from_base64(encoded);
  return [combined.slice(0, nonceLength), combined.slice(nonceLength)];
}

// --- Identity keys ---

export function generateKeyPair(): KeyPair {
  const { publicKey, privateKey } = sodium.crypto_box_keypair();
  return { publicKey: sodium.to_base64(publicKey), privateKey: sodium.to_base64(privateKey) };
}

/** Restores the pair from its private key. Throws if the text is not a valid key. */
export function keyPairFromPrivateKey(privateKey: string): KeyPair {
  const secret = sodium.from_base64(privateKey.trim());
  return { publicKey: sodium.to_base64(sodium.crypto_scalarmult_base(secret)), privateKey: sodium.to_base64(secret) };
}

/**
 * Digits two people compare through another channel to make sure that the server
 * did not replace a key. The result does not depend on the order of the arguments.
 */
export function safetyNumber(keyA: string, keyB: string): string {
  const hash = sodium.crypto_generichash(30, [keyA, keyB].sort().join('|'), null);
  const groups = Array.from({ length: 10 }, (_, i) => {
    const value = (hash[i * 3] << 16) | (hash[i * 3 + 1] << 8) | hash[i * 3 + 2];
    return String(value % 100_000).padStart(5, '0');
  });
  return groups.join(' ');
}

// --- Private messages ---

export function encryptFor(text: string, theirPublicKey: string, myPrivateKey: string): string {
  const nonce = sodium.randombytes_buf(sodium.crypto_box_NONCEBYTES);
  return join(nonce, sodium.crypto_box_easy(
    text, nonce, sodium.from_base64(theirPublicKey), sodium.from_base64(myPrivateKey)));
}

/**
 * Decrypts a message of a private chat, whoever sent it: crypto_box derives the same
 * shared key on both sides, so the sender can read their own messages too.
 */
export function decryptWith(encrypted: string, theirPublicKey: string, myPrivateKey: string): string {
  const [nonce, ciphertext] = split(encrypted, sodium.crypto_box_NONCEBYTES);
  return sodium.crypto_box_open_easy(
    ciphertext, nonce, sodium.from_base64(theirPublicKey), sodium.from_base64(myPrivateKey), 'text');
}

// --- Group messages ---

export const generateGroupKey = () => sodium.to_base64(sodium.crypto_secretbox_keygen());

export function encryptWithGroupKey(text: string, groupKey: string): string {
  const nonce = sodium.randombytes_buf(sodium.crypto_secretbox_NONCEBYTES);
  return join(nonce, sodium.crypto_secretbox_easy(text, nonce, sodium.from_base64(groupKey)));
}

export function decryptWithGroupKey(encrypted: string, groupKey: string): string {
  const [nonce, ciphertext] = split(encrypted, sodium.crypto_secretbox_NONCEBYTES);
  return sodium.crypto_secretbox_open_easy(ciphertext, nonce, sodium.from_base64(groupKey), 'text');
}

export const sealGroupKey = (groupKey: string, publicKey: string) =>
  sodium.to_base64(sodium.crypto_box_seal(sodium.from_base64(groupKey), sodium.from_base64(publicKey)));

export const openGroupKey = (sealed: string, { publicKey, privateKey }: KeyPair) =>
  sodium.to_base64(sodium.crypto_box_seal_open(
    sodium.from_base64(sealed), sodium.from_base64(publicKey), sodium.from_base64(privateKey)));

// --- Files ---

export interface EncryptedFile {
  data: string;
  key: string;
  nonce: string;
}

export function encryptFile(bytes: Uint8Array): EncryptedFile {
  const key = sodium.crypto_secretbox_keygen();
  const nonce = sodium.randombytes_buf(sodium.crypto_secretbox_NONCEBYTES);
  return {
    data: sodium.to_base64(sodium.crypto_secretbox_easy(bytes, nonce, key)),
    key: sodium.to_base64(key),
    nonce: sodium.to_base64(nonce),
  };
}

export function decryptFile({ data, key, nonce }: EncryptedFile): Uint8Array<ArrayBuffer> {
  return new Uint8Array(sodium.crypto_secretbox_open_easy(
    sodium.from_base64(data), sodium.from_base64(nonce), sodium.from_base64(key)));
}
