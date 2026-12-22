import { clsx, type ClassValue } from 'clsx';
import { twMerge } from 'tailwind-merge';
import { config } from '@/config';
import type { TranslationKey } from '@/i18n';

export function cn(...inputs: ClassValue[]) {
  return twMerge(clsx(inputs));
}

/** Turns a path from the server, such as "/uploads/user_1.png?v=2", into a full URL. */
export function getServerUrl(path: string | null | undefined): string | undefined {
  return path ? config.API_URL + path : undefined;
}

export function readAsDataUrl(file: File): Promise<string> {
  return new Promise((resolve, reject) => {
    const reader = new FileReader();
    reader.onload = () => resolve(reader.result as string);
    reader.onerror = () => reject(reader.error);
    reader.readAsDataURL(file);
  });
}

export const MAX_AVATAR_SIZE = 1024 * 1024;

/** The reason why the file cannot be an avatar, or null if it can. */
export function avatarProblem(file: File): TranslationKey | null {
  if (!['image/png', 'image/jpeg', 'image/gif', 'image/webp'].includes(file.type)) return 'profile.invalidImageType';
  return file.size > MAX_AVATAR_SIZE ? 'profile.imageTooLarge' : null;
}

/** Replies of the server to failed account commands. */
const accountErrors: Record<string, TranslationKey> = {
  'Invalid credentials': 'errors.invalidCredentials',
  'Username already exists': 'errors.userExists',
  'Invalid username': 'errors.invalidUsername',
  'Password must be 6 to 72 bytes long': 'errors.passwordLength',
};

export const accountErrorKey = (error: unknown): TranslationKey =>
  (error instanceof Error && accountErrors[error.message]) || 'errors.tryAgainLater';
