import { useCallback, useEffect, useRef, useState } from 'react';
import { useAuth } from '@/contexts/AuthContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useSocket } from '@/contexts/SocketContext';
import { getServerUrl } from '@/lib/utils';
import { decodeMessage, encodeMessage, type MessageContent } from '@/services/messageFormat';
import type { ChatRef, Reaction, ServerMessageRecord } from '@/types';
import type { DisplayContent } from '@/utils/preview';
import { parseJson } from '@/utils/protocol';

export interface ChatMessage {
  /** Negative while the server has not confirmed the message yet. */
  id: number;
  isOwn: boolean;
  senderName: string;
  senderAvatar?: string;
  content: DisplayContent;
  sentAt: string;
  editedAt: string | null;
  replyToId: number | null;
  reactions: Reaction[];
}

export const isPending = (message: ChatMessage) => message.id < 0;

/** Loads one chat and applies the user's actions to it at once, before the server confirms them. */
export function useChatMessages(chat: ChatRef, onSendFailed: () => void) {
  const { user, session } = useAuth();
  const { send, on } = useSocket();
  const { identity, changedContacts, encryptForContact, decryptForContact } = useE2EE();
  const { encryptForGroup, decryptForGroup } = useGroupE2EE();
  const [records, setRecords] = useState<ServerMessageRecord[] | null>(null);
  const [messages, setMessages] = useState<ChatMessage[]>([]);
  const nextRef = useRef(1);
  /** Decrypted messages by id: a refetch must not decrypt megabytes of files again. */
  const decrypted = useRef(new Map<number, { raw: string; content: MessageContent }>());

  const userId = user?.id;
  const groupId = chat.type === 'group' ? chat.id : null;
  const username = chat.type === 'private' ? chat.username : null;

  const reload = useCallback(() => {
    send(groupId !== null ? `GROUP_HISTORY ${groupId}` : `HISTORY ${username}`);
  }, [send, groupId, username]);

  useEffect(() => { reload(); }, [reload, session]);

  useEffect(() => {
    // Replies to requests of a previously opened chat may still arrive: ignore them.
    const unsubscribe = [
      on('HISTORY', payload => {
        const reply = parseJson<{ chat: string; messages: ServerMessageRecord[] }>(payload);
        if (reply && reply.chat === username) setRecords(reply.messages);
      }),
      on('GROUP_HISTORY', payload => {
        const reply = parseJson<{ group_id: number; messages: ServerMessageRecord[] }>(payload);
        if (reply && reply.group_id === groupId) setRecords(reply.messages);
      }),
      on('NEW_MESSAGE', sender => { if (sender === username) reload(); }),
      on('GROUP_NEW_MESSAGE', payload => { if (parseInt(payload) === groupId) reload(); }),
      on('GROUP_KEY_UPDATED', payload => { if (Number(payload) === groupId) reload(); }),
      on('MESSAGE_UPDATED', reload),
    ];
    return () => unsubscribe.forEach(off => off());
  }, [on, reload, groupId, username]);

  useEffect(() => {
    if (!records) return;
    let cancelled = false;

    const decryptAll = async () => {
      const getDecrypt = groupId !== null ? decryptForGroup(groupId) : decryptForContact(username!);
      const decrypt = await getDecrypt.catch(() => null);

      const getContent = (record: ServerMessageRecord): DisplayContent => {
        if (record.deleted) return { kind: 'deleted' };
        const known = decrypted.current.get(record.id);
        if (known?.raw === record.content) return known.content;
        try {
          if (!decrypt) return { kind: 'undecryptable' };
          const content = decodeMessage(record.content, decrypt);
          decrypted.current.set(record.id, { raw: record.content, content });
          return content;
        } catch {
          return { kind: 'undecryptable' };
        }
      };

      const loaded = records.map((record): ChatMessage => ({
        id: record.id,
        isOwn: record.sender_id === userId,
        senderName: record.sender_name || record.sender_login || '',
        senderAvatar: getServerUrl(record.sender_avatar),
        content: getContent(record),
        sentAt: record.sent_at,
        editedAt: record.edited_at,
        replyToId: record.reply_to_id,
        reactions: record.reactions,
      }));
      loaded.sort((a, b) => a.id - b.id);
      const lastId = loaded.at(-1)?.id ?? 0;
      // Keep what this copy of the history does not include yet: unconfirmed and just confirmed messages.
      if (!cancelled) setMessages(prev => [...loaded, ...prev.filter(m => isPending(m) || m.id > lastId)]);
    };

    decryptAll();
    return () => { cancelled = true; };
  }, [records, userId, groupId, username, identity, changedContacts, decryptForContact, decryptForGroup]);

  useEffect(() => {
    const confirm = (payload: string) => {
      const [id, ref] = payload.split(' ').map(Number);
      setMessages(prev => prev.some(m => m.id === id)
        ? prev.filter(m => m.id !== -ref)
        : prev.map(m => m.id === -ref ? { ...m, id } : m));
    };
    const unsubscribe = [
      on('SENT', confirm),
      on('GROUP_MESSAGE_SENT', confirm),
      // After a reconnect no confirmations will come; the reloaded history shows what was delivered.
      on('AUTH_OK', () => setMessages(prev => prev.filter(m => !isPending(m)))),
      on('SEND_FAILED', ref => {
        setMessages(prev => prev.filter(m => m.id !== -Number(ref)));
        onSendFailed();
      }),
    ];
    return () => unsubscribe.forEach(off => off());
  }, [on, onSendFailed]);

  const getEncrypt = useCallback(
    () => groupId !== null ? encryptForGroup(groupId) : encryptForContact(username!),
    [groupId, username, encryptForGroup, encryptForContact]);

  /** Throws if the message cannot be encrypted or there is no connection. */
  const sendMessage = useCallback(async (content: MessageContent, replyToId: number | null) => {
    const encoded = encodeMessage(content, await getEncrypt());
    const ref = nextRef.current++;
    const command = groupId !== null ? `SEND_GROUP ${groupId}` : `SEND ${username}`;
    const reply = replyToId ? `REPLY_TO ${replyToId} ` : '';
    if (!send(`${command} REF ${ref} ${reply}${encoded}`)) throw new Error('Not connected');
    setMessages(prev => [...prev, {
      id: -ref, isOwn: true, senderName: '', content, sentAt: new Date().toISOString(),
      editedAt: null, replyToId, reactions: [],
    }]);
  }, [getEncrypt, send, groupId, username]);

  const patch = useCallback((id: number, change: (message: ChatMessage) => Partial<ChatMessage>) => {
    setMessages(prev => prev.map(m => m.id === id ? { ...m, ...change(m) } : m));
  }, []);

  const editMessage = useCallback(async (id: number, text: string) => {
    const encrypt = await getEncrypt();
    if (!send(`EDIT_MESSAGE ${id} ${encrypt(text)}`)) throw new Error('Not connected');
    patch(id, () => ({ content: { kind: 'text', text }, editedAt: new Date().toISOString() }));
  }, [getEncrypt, send, patch]);

  const deleteMessage = useCallback((id: number) => {
    if (send(`DELETE_MESSAGE ${id}`)) patch(id, () => ({ content: { kind: 'deleted' }, reactions: [] }));
  }, [send, patch]);

  const toggleReaction = useCallback((id: number, emoji: string) => {
    if (!userId || !send(`REACT ${id} ${emoji}`)) return;
    patch(id, ({ reactions }) => {
      const others = reactions.filter(r => r.user_id !== userId || r.emoji !== emoji);
      return { reactions: others.length < reactions.length ? others : [...reactions, { emoji, user_id: userId }] };
    });
  }, [userId, send, patch]);

  return { messages, sendMessage, editMessage, deleteMessage, toggleReaction };
}
