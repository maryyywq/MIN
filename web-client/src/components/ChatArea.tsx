import React, { useState, useEffect, useRef, useMemo } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { MessageInput } from './MessageInput';
import { cn } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';
import toast from 'react-hot-toast';
import type { Message } from '@/types';
import { e2ee } from '@/services/e2ee';

interface ChatAreaProps {
  recipient: string;
  currentUserId: number;
  currentUser?: string;
  contacts: { username: string; name: string; status: string; lastSeen?: string; avatar?: string; id?: number }[];
  updateContactLastMessage?: (username: string, lastMessage?: { content: string; sentAt: string; deleted?: boolean }) => void;
}

function formatLastSeen(lastSeen: string | undefined, t: (key: string) => string): string {
  if (!lastSeen) return t('chat.offline');
  const now = new Date();
  const last = new Date(lastSeen);
  const diffMs = now.getTime() - last.getTime();
  const diffMins = Math.floor(diffMs / 60000);
  if (diffMins < 1) return t('chat.online');
  return `${t('chat.lastSeen')} ${diffMins} ${t('chat.minutesAgo')}`;
}

const PLAINTEXT_CACHE_PREFIX = 'plaintext_';

export const ChatArea: React.FC<ChatAreaProps> = ({ recipient, currentUserId, currentUser, contacts, updateContactLastMessage }) => {
  const [messages, setMessages] = useState<any[]>([]);
  const { send, on, off } = useSocket();
  const { encryptForUser, isReady, hasKeys, getPublicKeyForUser } = useE2EE();
  const { getGroupKey, encryptGroupMessage, decryptGroupMessage } = useGroupE2EE();
  const messagesEndRef = useRef<HTMLDivElement>(null);
  const { t } = useLanguage();

  const [tooltipMsg, setTooltipMsg] = useState<Message | null>(null);
  const [contextMenu, setContextMenu] = useState<{ x: number, y: number, message: Message } | null>(null);
  const [editMsg, setEditMsg] = useState<Message | null>(null);

  const chatInfo = useMemo(() => {
    if (recipient.startsWith('g:')) {
      const parts = recipient.split(':');
      const gId = parts[1];
      let gName = parts.slice(2).join(':');
      if (!gName || gName === 'Group') {
        const contact = contacts.find(c => c.id === parseInt(gId));
        if (contact?.name) gName = contact.name;
      }
      return { type: 'group', id: parseInt(gId), name: gName || 'Group', status: t('chat.groupChat') };
    }
    const contact = contacts.find(c => c.username === recipient);
    return {
      type: 'private',
      id: contact?.id || 0,
      name: contact?.name || contact?.username || recipient || '...',
      status: contact 
        ? (contact.status === 'online' ? t('chat.online') : formatLastSeen(contact.lastSeen, t))
        : t('chat.offline'),
    };
  }, [recipient, contacts, t]);

  const loadHistory = () => {
    if (chatInfo.type === 'group') send(`GROUP_HISTORY ${chatInfo.id} 50`);
    else send(`HISTORY ${recipient} 50`);
  };

  useEffect(() => {
    if (!recipient) return;

    const handleHistory = async (payload: string) => {
      try {
        const raw: any[] = JSON.parse(payload);
        let processed: any[] = await Promise.all(raw.map(async (msg) => {
          if (msg.deleted) return { ...msg, content: t('chat.deletedMessage') };
          
          if (chatInfo.type === 'group') {
            const key = await getGroupKey(chatInfo.id);
            if (!key) return { ...msg, content: t('chat.encryptedMessage') };
            try { return { ...msg, content: await decryptGroupMessage(chatInfo.id, msg.content) }; }
            catch { return { ...msg, content: t('chat.decryptionError') }; }
          } else {
            if (msg.sender_id === currentUserId) {
              const cached = localStorage.getItem(PLAINTEXT_CACHE_PREFIX + msg.id);
              return { ...msg, content: cached || t('chat.encryptedMessage') };
            }
            const otherKey = await getPublicKeyForUser(recipient);
            if (!otherKey) return { ...msg, content: t('chat.encryptedMessage') };
            try { return { ...msg, content: e2ee.decryptMessage(msg.content, otherKey) }; }
            catch { return { ...msg, content: t('chat.decryptionError') }; }
          }
        }));
        setMessages(processed.sort((a, b) => new Date(a.sent_at).getTime() - new Date(b.sent_at).getTime()));
      } catch (e) {}
    };

    on('HISTORY', handleHistory);
    on('GROUP_HISTORY', handleHistory);
    on('SENT', (id) => { 
        const realId = parseInt(id, 10);
        if (!isNaN(realId)) {
          setMessages(prev => prev.map(msg => {
            if (msg.sender_id === currentUserId && msg.id >= Date.now() - 30000) {
              localStorage.setItem(PLAINTEXT_CACHE_PREFIX + realId, msg.content);
              return { ...msg, id: realId };
            }
            return msg;
          }));
        }
        send('GET_CHATS'); 
    });
    on('MESSAGE_UPDATED', () => { loadHistory(); send('GET_CHATS'); });
    on('GROUP_NEW_MESSAGE', (p) => { if (p.startsWith(chatInfo.id.toString())) loadHistory(); send('GET_CHATS'); });
    on('NEW_MESSAGE', (s) => { if (s === recipient) loadHistory(); send('GET_CHATS'); });

    loadHistory();
    return () => { off('HISTORY'); off('GROUP_HISTORY'); off('SENT'); off('NEW_MESSAGE'); off('GROUP_NEW_MESSAGE'); off('MESSAGE_UPDATED'); };
  }, [recipient, chatInfo.id, chatInfo.type, currentUserId, t]);

  const handleSend = async (text: string) => {
    if (!text.trim()) return;
    try {
      const tempId = Date.now();
      if (chatInfo.type === 'group') {
        const enc = await encryptGroupMessage(chatInfo.id, text);
        send(`SEND_GROUP ${chatInfo.id} ${enc}`);
      } else {
        const enc = await encryptForUser(text, recipient);
        send(`SEND ${recipient} ${enc}`);
      }
      localStorage.setItem(PLAINTEXT_CACHE_PREFIX + tempId, text);
      setMessages(prev => [...prev, { id: tempId, sender_id: currentUserId, content: text, sent_at: new Date().toISOString(), deleted: false }]);
      send('GET_CHATS');
    } catch (err) { toast.error(t('errors.encryptionFailed')); }
  };

  const handleDelete = (id: number) => {
    setMessages(prev => prev.map(m => m.id === id ? { ...m, deleted: true, content: t('chat.deletedMessage') } : m));
    send(`DELETE_MESSAGE ${id}`);
    setContextMenu(null);
    send('GET_CHATS');
  };

  const handleEdit = async (msgId: number, newContent: string) => {
    try {
      const enc = chatInfo.type === 'group' 
        ? await encryptGroupMessage(chatInfo.id, newContent)
        : await encryptForUser(newContent, recipient);
      
      send(`EDIT_MESSAGE ${msgId} ${enc}`);
      setMessages(prev => prev.map(m => m.id === msgId ? { ...m, content: newContent, edited_at: new Date().toISOString() } : m));
      localStorage.setItem(PLAINTEXT_CACHE_PREFIX + msgId, newContent);
      setEditMsg(null);
      send('GET_CHATS');
    } catch (err) { toast.error(t('errors.encryptionFailed')); }
  };

  useEffect(() => { messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' }); }, [messages]);

  useEffect(() => {
    const handleClick = () => setContextMenu(null);
    document.addEventListener('click', handleClick);
    return () => document.removeEventListener('click', handleClick);
  }, []);

  return (
    <div className="flex flex-col h-full bg-background" onClick={() => setContextMenu(null)}>
      <div className="border-b px-4 py-3">
        <h2 className="font-semibold">{chatInfo.name}</h2>
        <p className="text-xs text-muted-foreground">{chatInfo.status}</p>
      </div>
      <div className="flex-1 overflow-y-auto p-4 space-y-4" onClick={(e) => e.stopPropagation()}>
        {messages.map((msg) => {
          const isOwn = msg.sender_id === currentUserId;
          const isSystem = msg.content === t('chat.decryptionError') || msg.content === t('chat.encryptedMessage') || msg.deleted;

          return (
            <div key={msg.id} className={cn("flex flex-col", isOwn ? "items-end" : "items-start")}>
              {chatInfo.type === 'group' && !isOwn && (
                <div className="flex items-center gap-2 mb-1 ml-1">
                  <div className="w-5 h-5 rounded-full bg-primary/20 flex items-center justify-center overflow-hidden shrink-0">
                    {msg.sender_avatar ? (
                      <img src={msg.sender_avatar} className="w-full h-full object-cover" alt="" />
                    ) : (
                      <span className="text-[10px] font-bold text-primary uppercase">
                        {(msg.sender_name || msg.sender_login || '?')[0]}
                      </span>
                    )}
                  </div>
                  <span className="text-[11px] font-semibold text-primary/80">
                    {msg.sender_name || msg.sender_login || 'User'}
                  </span>
                </div>
              )}

              <div 
                onMouseEnter={() => setTooltipMsg(msg)} onMouseLeave={() => setTooltipMsg(null)}
                onContextMenu={(e) => { e.preventDefault(); setContextMenu({ x: e.clientX, y: e.clientY, message: msg }); }}
                className={cn(
                  "max-w-[75%] rounded-lg px-4 py-2 shadow-sm relative", 
                  isOwn ? "bg-primary text-primary-foreground" : "bg-muted",
                  isSystem && "italic opacity-70"
                )}
              >
                <p className="text-sm">{msg.content}</p>
                <div className="flex items-center justify-end gap-1 mt-1">
                  {msg.edited_at && <span className="text-[10px] opacity-70">{t('chat.edited')}</span>}
                  <span className="text-[10px] opacity-70">
                    {new Date(msg.sent_at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', hour12: false })}
                  </span>
                </div>
                {tooltipMsg?.id === msg.id && (
                  <div className="absolute bottom-full mb-2 left-1/2 -translate-x-1/2 bg-black text-white text-[10px] rounded px-2 py-1 z-10 whitespace-nowrap">
                    {new Date(msg.sent_at).toLocaleString()}
                  </div>
                )}
              </div>
            </div>
          );
        })}
        <div ref={messagesEndRef} />
      </div>
      <MessageInput onSend={editMsg ? (text) => handleEdit(editMsg.id, text) : handleSend} disabled={!isReady} editMsg={editMsg} onCancelEdit={() => setEditMsg(null)} />
      {contextMenu && (
        <div className="fixed z-50 bg-popover border rounded shadow-md py-1 text-sm" style={{ left: contextMenu.x, top: contextMenu.y }}>
          {contextMenu.message.sender_id === currentUserId && !contextMenu.message.deleted && (
            <button className="w-full px-4 py-2 text-left hover:bg-accent" onClick={() => { setEditMsg(contextMenu.message); setContextMenu(null); }}>{t('chat.edit')}</button>
          )}
          <button className="w-full px-4 py-2 text-left hover:bg-accent text-destructive" onClick={() => handleDelete(contextMenu.message.id)}>{t('chat.delete')}</button>
        </div>
      )}
    </div>
  );
};