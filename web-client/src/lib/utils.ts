import { clsx, type ClassValue } from "clsx"
import { twMerge } from "tailwind-merge"
import { config } from '@/config';

export function cn(...inputs: ClassValue[]) {
  return twMerge(clsx(inputs))
}

export function debounce<T extends (...args: any[]) => any>(
  func: T,
  wait: number
): (...args: Parameters<T>) => void {
  let timeout: ReturnType<typeof setTimeout> | null = null;
  return (...args: Parameters<T>) => {
    if (timeout) clearTimeout(timeout);
    timeout = setTimeout(() => func(...args), wait);
  };
}

export function getServerUrl(path: string | null | undefined): string | undefined {
  if (!path) return undefined;
  if (path.startsWith('http') || path.startsWith('data:image') || path.startsWith('blob:')) return path;
  
  const cacheBuster = Date.now(); 
  
  return `${config.API_URL}${path.startsWith('/') ? '' : '/'}${path}?t=${cacheBuster}`;
}