export interface User {
  id: number;
  username: string;
  displayName?: string;
  status: 'online' | 'offline' | 'away' | 'busy';
  lastSeen?: string;
  avatar_url?: string;
}

export interface Message {
  id: number;
  sender_id: number;
  content: string;
  sent_at: string;
  edited_at?: string;
  deleted: boolean;
  reply_to_id?: number; // Поле для ответов
  sender_login?: string;
  sender_name?: string;
  sender_avatar?: string;
}

export interface Chat {
  id: number;
  type: 'private' | 'group';
  name: string;
  avatar?: string;
  lastMessage?: Message;
  unreadCount?: number;
}

export interface ServerResponse {
  status: string;
  payload: string;
  multiline?: string;
}

export function parseServerMessage(raw: string): ServerResponse {
  const trimmed = raw.trim();
  if (trimmed.startsWith('{') || trimmed.startsWith('[')) {
    return { status: 'JSON', payload: '', multiline: trimmed };
  }
  const spaceIndex = trimmed.indexOf(' ');
  if (spaceIndex === -1) {
    return { status: trimmed, payload: '', multiline: undefined };
  }
  const status = trimmed.slice(0, spaceIndex);
  const rest = trimmed.slice(spaceIndex + 1).trim();
  if (rest.startsWith('{') || rest.startsWith('[')) {
    return { status, payload: rest, multiline: undefined };
  }
  return { status, payload: rest, multiline: undefined };
}