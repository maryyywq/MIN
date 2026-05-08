import sodium from 'libsodium-wrappers';
import { e2ee } from './e2ee';

export async function generateGroupKey(): Promise<string> {
    await sodium.ready;
    const key = sodium.crypto_secretstream_xchacha20poly1305_keygen();
    return sodium.to_base64(key);
}

export async function encryptGroupKeyForUser(groupKeyBase64: string, recipientPublicKeyBase64: string): Promise<string> {
    return e2ee.encryptMessage(groupKeyBase64, recipientPublicKeyBase64);
}

export async function decryptGroupKeyDirect(encryptedBase64: string, privateKeyBase64: string): Promise<string> {
    await sodium.ready;
    const privateKey = sodium.from_base64(privateKeyBase64);
    const publicKey = sodium.from_base64(e2ee.getPublicKey()!); 
    const combined = sodium.from_base64(encryptedBase64);
    const nonce = combined.slice(0, sodium.crypto_box_NONCEBYTES);
    const ciphertext = combined.slice(sodium.crypto_box_NONCEBYTES);
    const decrypted = sodium.crypto_box_open_easy(
        ciphertext, nonce,
        sodium.from_base64(recipientPublicKeyBase64 || ''), 
        privateKey
    );
    return sodium.to_string(decrypted);
}

export async function encryptGroupMessage(keyBase64: string, message: string): Promise<string> {
    await sodium.ready;
    const key = sodium.from_base64(keyBase64);
    const res = sodium.crypto_secretbox_easy(message, sodium.randombytes_buf(sodium.crypto_secretbox_NONCEBYTES), key);
    return sodium.to_base64(res.nonce) + ':' + sodium.to_base64(res.ciphertext);
}

export async function decryptGroupMessage(keyBase64: string, encrypted: string): Promise<string> {
    await sodium.ready;
    const key = sodium.from_base64(keyBase64);
    const [nonceB64, cipherB64] = encrypted.split(':');
    const nonce = sodium.from_base64(nonceB64);
    const cipher = sodium.from_base64(cipherB64);
    const plain = sodium.crypto_secretbox_open_easy(cipher, nonce, key);
    return sodium.to_string(plain);
}