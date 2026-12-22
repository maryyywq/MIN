/**
 * A message is stored on the server either as "<encrypted text>" or, for files, as
 * "[E2E_META:<encrypted metadata>]<encrypted file>". The metadata holds the key of the file.
 */
export interface FileContent {
  kind: 'file';
  name: string;
  mime: string;
  size: number;
  key: string;
  nonce: string;
  /** Encrypted bytes in Base64. Empty in chat previews: the server cuts them off. */
  data: string;
}

export type MessageContent = { kind: 'text'; text: string } | FileContent;

const FILE_PATTERN = /^\[E2E_META:([^\]]+)\](.*)$/s;

export function encodeMessage(content: MessageContent, encrypt: (text: string) => string): string {
  if (content.kind === 'text') return encrypt(content.text);
  const { name, mime, size, key, nonce, data } = content;
  return `[E2E_META:${encrypt(JSON.stringify({ name, mime, size, key, nonce }))}]${data}`;
}

/** Throws if the message cannot be decrypted. */
export function decodeMessage(raw: string, decrypt: (encrypted: string) => string): MessageContent {
  const file = FILE_PATTERN.exec(raw);
  if (!file) return { kind: 'text', text: decrypt(raw) };
  return { kind: 'file', ...parseMetadata(decrypt(file[1])), data: file[2] };
}

function parseMetadata(text: string): Omit<FileContent, 'kind' | 'data'> {
  if (text.startsWith('{')) return JSON.parse(text);
  // Messages sent before version 1.1 use "name|mime|size|nonce|key"; the name itself may contain "|".
  const parts = text.split('|');
  const [mime, size, nonce, key] = parts.slice(-4);
  return { name: parts.slice(0, -4).join('|'), mime, size: Number(size), nonce, key };
}
