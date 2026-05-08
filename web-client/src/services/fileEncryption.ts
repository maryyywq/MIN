import sodium from 'libsodium-wrappers';

export const fileEncryption = {
  async encryptFile(file: File): Promise<{ encryptedBase64: string; keyBase64: string; nonceBase64: string }> {
    await sodium.ready;
    const key = sodium.crypto_secretbox_keygen();
    const nonce = sodium.randombytes_buf(sodium.crypto_secretbox_NONCEBYTES);
    const arrayBuffer = await file.arrayBuffer();
    const uint8Array = new Uint8Array(arrayBuffer);
    const encryptedBytes = sodium.crypto_secretbox_easy(uint8Array, nonce, key);

    return {
      encryptedBase64: sodium.to_base64(encryptedBytes),
      keyBase64: sodium.to_base64(key),
      nonceBase64: sodium.to_base64(nonce)
    };
  },

  async decryptFile(encryptedBase64: string, keyBase64: string, nonceBase64: string): Promise<Blob> {
    await sodium.ready;
    const key = sodium.from_base64(keyBase64);
    const nonce = sodium.from_base64(nonceBase64);
    const encryptedBytes = sodium.from_base64(encryptedBase64);
    const decryptedBytes = sodium.crypto_secretbox_open_easy(encryptedBytes, nonce, key);
    return new Blob([decryptedBytes]);
  }
};