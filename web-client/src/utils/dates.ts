import type { Translate } from '@/i18n/LanguageContext';

const DAY_MS = 24 * 60 * 60 * 1000;

const isSameDay = (a: Date, b: Date) => a.toDateString() === b.toDateString();
const isYesterday = (date: Date, now: Date) => isSameDay(date, new Date(now.getTime() - DAY_MS));

export const formatTime = (date: string, locale: string) =>
  new Date(date).toLocaleTimeString(locale, { hour: '2-digit', minute: '2-digit', hour12: false });

export const formatDateTime = (date: string, locale: string) =>
  new Date(date).toLocaleString(locale, { hour12: false });

/** Short form for the chat list: time today, "yesterday", then the date. */
export function formatChatTime(iso: string, locale: string, t: Translate, now = new Date()): string {
  const date = new Date(iso);
  if (isSameDay(date, now)) return formatTime(iso, locale);
  if (isYesterday(date, now)) return t('chat.yesterday');
  return date.toLocaleDateString(locale, { day: 'numeric', month: 'short' });
}

export function formatLastSeen(iso: string, locale: string, t: Translate, now = new Date()): string {
  const date = new Date(iso);
  const time = formatTime(iso, locale);
  if (isSameDay(date, now)) return `${t('chat.lastSeen')} ${t('chat.todayAt')} ${time}`;
  if (isYesterday(date, now)) return `${t('chat.lastSeen')} ${t('chat.yesterdayAt')} ${time}`;
  const day = date.toLocaleDateString(locale, { day: '2-digit', month: '2-digit' });
  return `${t('chat.lastSeen')} ${day} ${t('chat.at')} ${time}`;
}
