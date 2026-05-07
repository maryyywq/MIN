import React, { useState, useEffect, useRef } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useE2EE } from '@/contexts/E2EEContext';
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
  contacts: { username: string; name: string; status: string; lastSeen?: string; avatar?: string }[];
  updateContactLastMessage?: (username: string, lastMessage?: { content: string; sentAt: string; deleted?: boolean }) => void;
}

function formatLastSeen(lastSeen: string | undefined, t: (key: string) => string): string {
  if (!lastSeen) return t('chat.offline');
  const now = new Date();
  const last = new Date(lastSeen);
  const diffMs = now.getTime() - last.getTime();
  const diffMins = Math.floor(diffMs / 60000);
  const diffHours = Math.floor(diffMs / 3600000);
  const diffDays = Math.floor(diffMs / 86400000);
  if (diffMins < 1) return t('chat.online');
  if (diffMins < 60) return `${t('chat.lastSeen')} ${diffMins} ${t('chat.minutesAgo')}`;
  if (diffHours < 24) return `${t('chat.lastSeen')} ${diffHours} ${t('chat.hoursAgo')}`;
  if (diffDays < 7) return `${t('chat.lastSeen')} ${diffDays} ${t('chat.daysAgo')}`;
  return `${t('chat.lastSeen')} ${last.toLocaleDateString(undefined, { day: 'numeric', month: 'short', hour: '2-digit', minute: '2-digit', hour12: false })}`;
}

const PLAINTEXT_CACHE_PREFIX = 'plaintext_';

export const ChatArea: React.FC<ChatAreaProps> = ({ recipient, currentUserId, currentUser, contacts, updateContactLastMessage }) => {
  const [messages, setMessages] = useState<Message[]>([]);
  const { send, on, off } = useSocket();
  const { encryptForUser, decryptFromUser, isReady, hasKeys, getPublicKeyForUser } = useE2EE();
  const messagesEndRef = useRef<HTMLDivElement>(null);
  const { t } = useLanguage();

  const [tooltipMsg, setTooltipMsg] = useState<Message | null>(null);
  const [contextMenu, setContextMenu] = useState<{ x: number, y: number, message: Message } | null>(null);
  const [editMsg, setEditMsg] = useState<Message | null>(null);

  const contact = contacts.find(c => c.username === recipient);
  const displayName = contact?.name || recipient;
  const statusText = contact?.status === 'online' ? t('chat.online') : formatLastSeen(contact?.lastSeen, t);

  const getPlainText = (messageId: number): string | null => {
    return localStorage.getItem(PLAINTEXT_CACHE_PREFIX + messageId);
  };

  const setPlainText = (messageId: number, text: string) => {
    try {
      localStorage.setItem(PLAINTEXT_CACHE_PREFIX + messageId, text);
    } catch (e) {
      const keys = Object.keys(localStorage).filter(k => k.startsWith(PLAINTEXT_CACHE_PREFIX));
      if (keys.length > 200) {
        keys.slice(0, 50).forEach(k => localStorage.removeItem(k));
      }
    }
  };

  const loadHistory = () => {
    send(`HISTORY ${recipient} 50`);
  };

  useEffect(() => {
    if (!recipient) return;

    const handleHistory = async (payload: string) => {
      try {
        const rawMessages: Message[] = JSON.parse(payload);
        const processed = rawMessages.map((msg) => {
          if (msg.deleted) {
            return { ...msg, content: t('chat.deletedMessage') };
          }
          return msg;
        });

        const recipientKey = await getPublicKeyForUser(recipient);
        const decrypted = await Promise.all(
          processed.map(async (msg) => {
            if (msg.deleted) return msg;
            const isMine = msg.sender_id === currentUserId;
            if (isMine) {
              const cached = getPlainText(msg.id);
              if (cached) return { ...msg, content: cached };
              return msg;
            } else {
              if (!recipientKey) return msg;
              try {
                const content = e2ee.decryptMessage(msg.content, recipientKey);
                return { ...msg, content };
              } catch {
                return { ...msg, content: msg.content };
              }
            }
          })
        );

        const sorted = decrypted.sort((a, b) => new Date(a.sent_at).getTime() - new Date(b.sent_at).getTime());
        setMessages(sorted);
      } catch (e) {
        console.error('Failed to parse history', e);
      }
    };

    const handleSent = (messageId: string) => {
      const realId = parseInt(messageId, 10);
      if (!isNaN(realId)) {
        setMessages(prev => {
          const updated = prev.map(msg => {
            if (msg.sender_id === currentUserId && msg.id >= Date.now() - 30000) {
              setPlainText(realId, msg.content);
              localStorage.removeItem(PLAINTEXT_CACHE_PREFIX + msg.id);
              return { ...msg, id: realId };
            }
            return msg;
          });
          return updated;
        });
      }
    };

    const handleNewMessage = (senderUsername: string) => {
      if (senderUsername === currentUser) return;
      loadHistory();
      send('GET_CHATS'); // фоновая синхронизация
    };

    const handleMessageUpdated = () => {
      loadHistory();
      send('GET_CHATS'); // фоновая синхронизация
    };

    on('HISTORY', handleHistory);
    on('SENT', handleSent);
    on('NEW_MESSAGE', handleNewMessage);
    on('MESSAGE_UPDATED', handleMessageUpdated);
    loadHistory();

    return () => {
      off('HISTORY');
      off('SENT');
      off('NEW_MESSAGE');
      off('MESSAGE_UPDATED');
    };
  }, [recipient, currentUserId, currentUser, on, off, send, getPublicKeyForUser, t]);

  const handleSend = async (text: string) => {
    if (!text.trim()) return;
    if (!isReady || !hasKeys) {
      toast.error(t('errors.encryptionKeysMissing'));
      return;
    }
    try {
      const encrypted = await encryptForUser(text, recipient);
      send(`SEND ${recipient} ${encrypted}`);
      send('GET_CHATS');
      const tempId = Date.now();
      setPlainText(tempId, text);
      setMessages(prev => [...prev, {
        id: tempId,
        sender_id: currentUserId,
        content: text,
        sent_at: new Date().toISOString(),
        deleted: false,
      }]);
    } catch (err: any) {
      console.error('Encryption/send failed:', err);
      toast.error(t('errors.encryptionFailed'));
    }
  };

  const handleDelete = (msgId: number) => {
    send(`DELETE_MESSAGE ${msgId}`);
    setMessages(prev =>
      prev.map(m =>
        m.id === msgId ? { ...m, deleted: true, content: t('chat.deletedMessage') } : m
      )
    );
    setContextMenu(null);
    // Оптимистичное обновление списка чатов
    if (updateContactLastMessage) {
      updateContactLastMessage(recipient, {
        content: t('chat.deletedMessage'),
        sentAt: new Date().toISOString(),
        deleted: true,
      });
    }
    send('GET_CHATS'); // для подстраховки
  };

  const handleEdit = async (msgId: number, newContent: string) => {
    try {
      const encrypted = await encryptForUser(newContent, recipient);
      send(`EDIT_MESSAGE ${msgId} ${encrypted}`);
      setMessages(prev =>
        prev.map(m =>
          m.id === msgId ? { ...m, content: newContent, edited_at: new Date().toISOString() } : m
        )
      );
      setPlainText(msgId, newContent);
      setEditMsg(null);
      // Оптимистичное обновление списка чатов
      if (updateContactLastMessage) {
        updateContactLastMessage(recipient, {
          content: newContent,
          sentAt: new Date().toISOString(),
          deleted: false,
        });
      }
      send('GET_CHATS');
    } catch (err) {
      console.error('Edit failed', err);
    }
  };

  useEffect(() => {
    messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' });
  }, [messages]);

  useEffect(() => {
    const handleClick = () => setContextMenu(null);
    document.addEventListener('click', handleClick);
    return () => document.removeEventListener('click', handleClick);
  }, []);

  return (
    <div className="flex flex-col h-full bg-background" onClick={() => setContextMenu(null)}>
      <div className="border-b px-4 py-3">
        <h2 className="font-semibold">{displayName}</h2>
        <p className="text-xs text-muted-foreground">{statusText}</p>
      </div>
      <div className="flex-1 overflow-y-auto p-4 space-y-4" onClick={(e) => e.stopPropagation()}>
        {messages.map((msg) => {
          const isOwn = msg.sender_id === currentUserId;
          return (
            <div key={msg.id} className={cn("flex", isOwn ? "justify-end" : "justify-start")}
              onMouseEnter={() => setTooltipMsg(msg)}
              onMouseLeave={() => setTooltipMsg(null)}
              onContextMenu={(e) => {
                e.preventDefault();
                setContextMenu({ x: e.clientX, y: e.clientY, message: msg });
              }}
            >
              <div className={cn(
                "max-w-[75%] rounded-lg px-4 py-2 shadow-sm relative",
                isOwn ? "bg-primary text-primary-foreground" : "bg-muted",
                msg.deleted ? "italic opacity-70" : ""
              )}>
                <p className="text-sm">{msg.content}</p>
                <div className="flex items-center justify-end gap-1 mt-1">
                  {msg.edited_at && <span className="text-[10px] opacity-70">{t('chat.edited')}</span>}
                  <span className="text-[10px] opacity-70">
                    {new Date(msg.sent_at).toLocaleTimeString(undefined, { hour: '2-digit', minute: '2-digit', hour12: false })}
                  </span>
                </div>
                {tooltipMsg?.id === msg.id && (
                  <div className="absolute bottom-full mb-2 left-1/2 -translate-x-1/2 bg-black text-white text-xs rounded py-1 px-2 whitespace-nowrap z-10">
                    <div>{new Date(msg.sent_at).toLocaleString(undefined, { hour12: false })}</div>
                    {msg.edited_at && (
                      <div className="text-[10px] opacity-70">
                        {t('chat.edited')}: {new Date(msg.edited_at).toLocaleString(undefined, { hour12: false })}
                      </div>
                    )}
                  </div>
                )}
              </div>
            </div>
          );
        })}
        <div ref={messagesEndRef} />
      </div>
      <MessageInput
        onSend={editMsg ? (text) => handleEdit(editMsg.id, text) : handleSend}
        disabled={!recipient || !isReady || !hasKeys}
        editMsg={editMsg}
        onCancelEdit={() => setEditMsg(null)}
      />
      {contextMenu && (
        <div
          className="fixed z-50 bg-popover border rounded-md shadow-md py-1 text-sm"
          style={{ left: contextMenu.x, top: contextMenu.y }}
        >
          {contextMenu.message.sender_id === currentUserId && !contextMenu.message.deleted && (
            <>
              <button className="w-full px-3 py-1.5 text-left hover:bg-accent" onClick={() => {
                setEditMsg(contextMenu.message);
                setContextMenu(null);
              }}>{t('chat.edit')}</button>
              <button className="w-full px-3 py-1.5 text-left hover:bg-accent text-destructive" onClick={() => handleDelete(contextMenu.message.id)}>{t('chat.delete')}</button>
            </>
          )}
          {contextMenu.message.sender_id !== currentUserId && (
            <button className="w-full px-3 py-1.5 text-left hover:bg-accent text-destructive" onClick={() => handleDelete(contextMenu.message.id)}>{t('chat.delete')}</button>
          )}
        </div>
      )}
    </div>
  );
};