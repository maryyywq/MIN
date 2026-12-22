/** Shapes of the JSON the server sends. */

export interface UserSummary {
  id: number;
  username: string;
  display_name: string | null;
  avatar_url: string | null;
}

export interface GroupMember extends UserSummary {
  role: 'admin' | 'member';
}

export interface Reaction {
  emoji: string;
  user_id: number;
}

export interface ServerMessageRecord {
  id: number;
  sender_id: number;
  content: string;
  sent_at: string;
  edited_at: string | null;
  deleted: boolean;
  reply_to_id: number | null;
  reactions: Reaction[];
  /** Only in groups. */
  sender_login?: string;
  sender_name?: string | null;
  sender_avatar?: string | null;
}

export interface ServerChat {
  id: number;
  chat_type: 'private' | 'group';
  other_username: string | null;
  other_display_name: string | null;
  other_avatar_url: string | null;
  other_status: 'online' | 'offline' | null;
  other_last_seen: string | null;
  last_msg_id: number | null;
  last_sender_id: number | null;
  last_content: string | null;
  last_sent_at: string | null;
  last_deleted: boolean | null;
}

/** Identifies a chat. Private chats and groups are numbered separately, so an id alone is ambiguous. */
export type ChatRef = { type: 'private'; username: string } | { type: 'group'; id: number };

export const chatKey = (ref: ChatRef) => ref.type === 'group' ? `group:${ref.id}` : `private:${ref.username}`;

export interface Chat {
  ref: ChatRef;
  name: string;
  avatar?: string;
  isOnline: boolean;
  lastSeen?: string;
  lastMessage?: { preview: string; sentAt: string };
}
