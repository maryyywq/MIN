import { describe, expect, it } from 'vitest';
import { decodeMessage, encodeMessage, type FileContent } from './messageFormat';

const encrypt = (text: string) => btoa(encodeURIComponent(text));
const decrypt = (text: string) => decodeURIComponent(atob(text));

const file: FileContent = {
  kind: 'file', name: 'a|b:c].png', mime: 'image/png', size: 3, key: 'SECRET', nonce: 'NONCE', data: 'DATA',
};

describe('message format', () => {
  it('round-trips text and files', () => {
    expect(decodeMessage(encodeMessage({ kind: 'text', text: 'hi' }, encrypt), decrypt)).toEqual({ kind: 'text', text: 'hi' });
    expect(decodeMessage(encodeMessage(file, encrypt), decrypt)).toEqual(file);
  });

  it('never shows the file key to the server', () => {
    const encoded = encodeMessage(file, encrypt);
    expect(encoded).not.toContain('SECRET');
    expect(encoded).not.toContain(file.name);
  });

  it('reads files sent by versions before 1.1', () => {
    const raw = `[E2E_META:${encrypt('a|b.png|image/png|3|NONCE|SECRET')}]DATA`;
    expect(decodeMessage(raw, decrypt)).toEqual({ ...file, name: 'a|b.png' });
  });
});
