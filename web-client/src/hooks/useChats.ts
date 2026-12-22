import { useCallback, useEffect, useState } from 'react';
import { useAuth } from '@/contexts/AuthContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useSocket } from '@/contexts/SocketContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { getServerUrl } from '@/lib/utils';
import { decodeMessage } from '@/services/messageFormat';
import type { Chat, ServerChat } from '@/types';
import { previewOf, type DisplayContent } from '@/utils/preview';
import { parseJson } from '@/utils/protocol';

const REFETCH_ON = [
  'NEW_CHAT', 'NEW_MESSAGE', 'GROUP_NEW_MESSAGE', 'MESSAGE_UPDATED', 'GROUP_KEY_UPDATED', 'SENT', 'GROUP_MESSAGE_SENT',
];

const sentTime = (chat: Chat) => chat.lastMessage ? Date.parse(chat.lastMessage.sentAt) : 0;

/** The chat list with decrypted previews, newest first. Refetched on every event that may change it. */
export function useChats() {
  const { user, session } = useAuth();
  const { send, on } = useSocket();
  const { identity, changedContacts, decryptForContact } = useE2EE();
  const { decryptForGroup } = useGroupE2EE();
  const { t } = useLanguage();
  const [rawChats, setRawChats] = useState<ServerChat[]>([]);
  const [chats, setChats] = useState<Chat[]>([]);
  const userId = user?.id;

  const refetch = useCallback(() => { send('GET_CHATS'); }, [send]);

  useEffect(() => {
    if (userId) refetch();
  }, [userId, session, refetch]);

  useEffect(() => on('CHATS', payload => setRawChats(parseJson<ServerChat[]>(payload) ?? [])), [on]);

  useEffect(() => {
    const unsubscribe = REFETCH_ON.map(status => on(status, refetch));
    return () => unsubscribe.forEach(off => off());
  }, [on, refetch]);

  useEffect(() => {
    let cancelled = false;

    const getPreview = async (chat: ServerChat): Promise<string> => {
      if (chat.last_deleted) return previewOf({ kind: 'deleted' }, t);
      let content: DisplayContent;
      try {
        const decrypt = chat.chat_type === 'group'
          ? await decryptForGroup(chat.id)
          : await decryptForContact(chat.other_username!);
        content = decodeMessage(chat.last_content ?? '', decrypt);
      } catch {
        content = { kind: 'undecryptable' };
      }
      const preview = previewOf(content, t);
      return chat.last_sender_id === userId ? `${t('chat.you')}: ${preview}` : preview;
    };

    const toChat = async (chat: ServerChat): Promise<Chat> => ({
      ref: chat.chat_type === 'group'
        ? { type: 'group', id: chat.id }
        : { type: 'private', username: chat.other_username! },
      name: chat.other_display_name || chat.other_username || t('chat.groupChat'),
      avatar: getServerUrl(chat.other_avatar_url),
      isOnline: chat.other_status === 'online',
      lastSeen: chat.other_last_seen ?? undefined,
      lastMessage: chat.last_msg_id && chat.last_sent_at
        ? { preview: await getPreview(chat), sentAt: chat.last_sent_at }
        : undefined,
    });

    Promise.all(rawChats.map(toChat)).then(result => {
      if (!cancelled) setChats(result.sort((a, b) => sentTime(b) - sentTime(a)));
    });
    return () => { cancelled = true; };
  }, [rawChats, userId, identity, changedContacts, decryptForContact, decryptForGroup, t]);

  return { chats, refetch };
}
