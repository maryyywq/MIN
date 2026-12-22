import { decryptFile, encryptFile } from '@/services/crypto';
import type { FileContent } from '@/services/messageFormat';

export const MAX_FILE_SIZE = 10 * 1024 * 1024;

export async function encryptToContent(file: File): Promise<FileContent> {
  const encrypted = encryptFile(new Uint8Array(await file.arrayBuffer()));
  return { kind: 'file', name: file.name, mime: file.type, size: file.size, ...encrypted };
}

export const decryptToBlob = (file: FileContent) => new Blob([decryptFile(file)], { type: file.mime });

/** Decrypts the file and saves it to the user's disk. Throws if the file is damaged. */
export function downloadFile(file: FileContent): void {
  const url = URL.createObjectURL(decryptToBlob(file));
  const link = document.createElement('a');
  link.href = url;
  link.download = file.name;
  link.click();
  URL.revokeObjectURL(url);
}
