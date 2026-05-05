// src/types/index.ts

export interface User {
  id: number;
  username: string;
  displayName?: string;
  status: 'online' | 'offline' | 'away' | 'busy';
  lastSeen?: string;
}

export interface Message {
  id: number;
  sender_id: number;
  content: string;
  sent_at: string;
  edited_at?: string;
  deleted: boolean;
  reply_to_id?: number;
  forwarded_from_id?: number;
  thread_root_id?: number;
}

export interface Chat {
  id: number;
  type: 'private' | 'group';
  name: string;
  avatar?: string;
  lastMessage?: Message;
  unreadCount?: number;
}