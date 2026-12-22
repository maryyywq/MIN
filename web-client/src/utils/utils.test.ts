import { describe, expect, it } from 'vitest';
import type { Translate } from '@/i18n/LanguageContext';
import { formatChatTime, formatLastSeen } from './dates';
import { encodeArg, parseJson, parseServerMessage } from './protocol';
import { isValidUsername } from './username';

describe('protocol', () => {
  it('splits a line into the status and the payload', () => {
    expect(parseServerMessage('SENT 5 1')).toEqual({ status: 'SENT', payload: '5 1' });
    expect(parseServerMessage('LOGGED_OUT')).toEqual({ status: 'LOGGED_OUT', payload: '' });
  });

  it('encodes everything that has a meaning in the protocol', () => {
    expect(encodeArg('a "b"\n%')).toBe('a%20%22b%22%0A%25');
  });

  it('returns null for malformed JSON', () => {
    expect(parseJson('{')).toBeNull();
  });
});

describe('isValidUsername', () => {
  it('accepts letters of any alphabet', () => expect(isValidUsername('Мария_1')).toBe(true));
  it.each(['', 'a b', 'a:b', 'a"b', 'a%20', 'a\nb', 'я'.repeat(32)])('rejects %j', name => {
    expect(isValidUsername(name)).toBe(false);
  });
});

describe('dates', () => {
  const t: Translate = key => key;
  const now = new Date(2025, 0, 10, 1, 0);

  it('names yesterday by the calendar, not by 24 hours', () => {
    const lateEvening = new Date(2025, 0, 9, 23, 0).toISOString();
    expect(formatChatTime(lateEvening, 'en-GB', t, now)).toBe('chat.yesterday');
    expect(formatLastSeen(lateEvening, 'en-GB', t, now)).toBe('chat.lastSeen chat.yesterdayAt 23:00');
  });
});
