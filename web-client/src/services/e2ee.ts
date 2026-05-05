import sodium from 'libsodium-wrappers';

class E2EEService {
  private static instance: E2EEService;
  private ready = false;
  private privateKey: string | null = null;
  private publicKey: string | null = null;

  private constructor() {}

  public static getInstance(): E2EEService {
    if (!E2EEService.instance) {
      E2EEService.instance = new E2EEService();
    }
    return E2EEService.instance;
  }

  async init(): Promise<void> {
    await sodium.ready;
    this.ready = true;
    this.loadKeysFromStorage();
  }

  private loadKeysFromStorage(): void {
    this.privateKey = localStorage.getItem('e2ee_private_key');
    this.publicKey = localStorage.getItem('e2ee_public_key');
  }

  private saveKeysToStorage(privateKey: string, publicKey: string): void {
    localStorage.setItem('e2ee_private_key', privateKey);
    localStorage.setItem('e2ee_public_key', publicKey);
    this.privateKey = privateKey;
    this.publicKey = publicKey;
  }

  hasKeys(): boolean {
    return this.privateKey !== null && this.publicKey !== null;
  }

  getPublicKey(): string | null {
    return this.publicKey;
  }

  generateKeyPair(): { publicKey: string; privateKey: string } {
    if (!this.ready) throw new Error('Sodium not ready');
    const keyPair = sodium.crypto_box_keypair();
    return {
      publicKey: sodium.to_base64(keyPair.publicKey),
      privateKey: sodium.to_base64(keyPair.privateKey),
    };
  }

  generateAndSaveKeyPair(): { publicKey: string; privateKey: string } {
    const keys = this.generateKeyPair();
    this.saveKeysToStorage(keys.privateKey, keys.publicKey);
    return keys;
  }

  encryptMessage(
    message: string,
    recipientPublicKeyBase64: string
  ): string {
    if (!this.ready) throw new Error('Sodium not ready');
    if (!this.privateKey) throw new Error('Private key not available');

    const recipientPublicKey = sodium.from_base64(recipientPublicKeyBase64);
    const senderPrivateKey = sodium.from_base64(this.privateKey);

    const nonce = sodium.randombytes_buf(sodium.crypto_box_NONCEBYTES);
    const ciphertext = sodium.crypto_box_easy(
      message,
      nonce,
      recipientPublicKey,
      senderPrivateKey
    );

    const combined = new Uint8Array(nonce.length + ciphertext.length);
    combined.set(nonce, 0);
    combined.set(ciphertext, nonce.length);

    return sodium.to_base64(combined);
  }

  decryptMessage(
    encryptedBase64: string,
    senderPublicKeyBase64: string
  ): string {
    if (!this.ready) throw new Error('Sodium not ready');
    if (!this.privateKey) throw new Error('Private key not available');

    const combined = sodium.from_base64(encryptedBase64);
    const senderPublicKey = sodium.from_base64(senderPublicKeyBase64);
    const recipientPrivateKey = sodium.from_base64(this.privateKey);

    const nonce = combined.slice(0, sodium.crypto_box_NONCEBYTES);
    const ciphertext = combined.slice(sodium.crypto_box_NONCEBYTES);

    return sodium.crypto_box_open_easy(
      ciphertext,
      nonce,
      senderPublicKey,
      recipientPrivateKey,
      'text'
    );
  }

  clearKeys(): void {
    localStorage.removeItem('e2ee_private_key');
    localStorage.removeItem('e2ee_public_key');
    this.privateKey = null;
    this.publicKey = null;
  }
}

export const e2ee = E2EEService.getInstance();