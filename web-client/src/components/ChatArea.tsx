import React, { useState, useEffect, useRef, useMemo } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { MessageInput } from './MessageInput';
import { cn, getServerUrl } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';
import toast from 'react-hot-toast';
import type { Message } from '@/types';
import { e2ee } from '@/services/e2ee';
import { GroupSettingsDialog } from './GroupSettingsDialog';

interface ChatAreaProps {
  recipient: string;
  currentUserId: number;
  currentUser?: string;
  contacts: any[];
  updateContactLastMessage?: (username: string, lastMessage?: any) => void;
}

const PLAINTEXT_CACHE_PREFIX = 'plaintext_';

export const ChatArea: React.FC<ChatAreaProps> = ({ recipient, currentUserId, currentUser, contacts, updateContactLastMessage }) => {
  const [messages, setMessages] = useState<any[]>([]);
  const { send, on, off } = useSocket();
  const { encryptForUser, isReady, hasKeys, getPublicKeyForUser } = useE2EE();
  const { getGroupKey, encryptGroupMessage, decryptGroupMessage } = useGroupE2EE();
  const messagesEndRef = useRef<HTMLDivElement>(null);
  const { t, language } = useLanguage();

  const [tooltipMsg, setTooltipMsg] = useState<Message | null>(null);
  const [contextMenu, setContextMenu] = useState<{ x: number, y: number, message: Message } | null>(null);
  const [editMsg, setEditMsg] = useState<Message | null>(null);
  const [replyMsg, setReplyMsg] = useState<Message | null>(null);
  const [isGroupSettingsOpen, setIsGroupSettingsOpen] = useState(false);
  const [highlightedMsgId, setHighlightedMsgId] = useState<number | null>(null);

  const chatInfo = useMemo(() => {
    if (recipient.startsWith('g:')) {
      const parts = recipient.split(':');
      const gId = parts[1];
      let gName = parts.slice(2).join(':');
      const contact = contacts.find(c => c.id === parseInt(gId));
      return { type: 'group', id: parseInt(gId), name: contact?.name || gName || 'Group', avatar: contact?.avatar, status: t('chat.groupChat') };
    }
    const contact = contacts.find(c => c.username === recipient);
    
    // Форматирование статуса онлайна и времени
    let statusText = contact?.status === 'online' ? t('chat.online') : t('chat.offline');
    
    if (contact?.status !== 'online' && contact?.lastSeen) {
      const date = new Date(contact.lastSeen);
      const now = new Date();
      
      const isToday = date.getDate() === now.getDate() && date.getMonth() === now.getMonth() && date.getFullYear() === now.getFullYear();
      
      const yesterday = new Date(now);
      yesterday.setDate(yesterday.getDate() - 1);
      const isYesterday = date.getDate() === yesterday.getDate() && date.getMonth() === yesterday.getMonth() && date.getFullYear() === yesterday.getFullYear();

      const locale = language === 'ru' ? 'ru-RU' : 'en-GB';
      const timeStr = date.toLocaleTimeString(locale, { hour: '2-digit', minute: '2-digit', hour12: false });
      
      if (isToday) {
        statusText = `${t('chat.lastSeen')} ${t('chat.todayAt')} ${timeStr}`;
      } else if (isYesterday) {
        statusText = `${t('chat.lastSeen')} ${t('chat.yesterdayAt')} ${timeStr}`;
      } else {
        const dateStr = date.toLocaleDateString(locale, { day: '2-digit', month: '2-digit' });
        statusText = `${t('chat.lastSeen')} ${dateStr} ${t('chat.at')} ${timeStr}`;
      }
    }

    return {
      type: 'private',
      id: contact?.id || 0,
      name: contact?.name || contact?.username || recipient || '...',
      avatar: contact?.avatar,
      status: statusText
    };
  }, [recipient, contacts, t, language]);

  const loadHistory = () => {
    if (chatInfo.type === 'group') send(`GROUP_HISTORY ${chatInfo.id} 50`);
    else send(`HISTORY ${recipient} 50`);
  };

  useEffect(() => {
    setMessages([]);
    loadHistory();
  }, [recipient]);

  const performDecryption = async (rawMsgs: any[]) => {
    try {
      const groupKey = chatInfo.type === 'group' ? await getGroupKey(chatInfo.id) : null;
      const otherKey = chatInfo.type === 'private' ? await getPublicKeyForUser(recipient) : null;

      const processed = await Promise.all(rawMsgs.map(async (msg) => {
        if (msg.deleted) return { ...msg, content: t('chat.deletedMessage'), isSystem: true, isDecrypted: true };
        if (msg.isDecrypted && !msg.forceRefresh) return msg;
        
        let content = msg.rawContent || msg.content;
        let isSystem = false;

        try {
          if (chatInfo.type === 'group') {
            if (groupKey) content = await decryptGroupMessage(chatInfo.id, content);
            else { content = t('chat.encryptedMessage'); isSystem = true; }
          } else {
            if (msg.sender_id === currentUserId) {
              const cached = localStorage.getItem(PLAINTEXT_CACHE_PREFIX + msg.id);
              content = cached || t('chat.encryptedMessage');
              if (!cached) isSystem = true;
            } else if (otherKey) {
              content = e2ee.decryptMessage(content, otherKey);
            } else { content = t('chat.encryptedMessage'); isSystem = true; }
          }
        } catch (e) { content = t('chat.decryptionError'); isSystem = true; }
        return { ...msg, content, isSystem, isDecrypted: true, rawContent: msg.rawContent || msg.content, forceRefresh: false };
      }));

      setMessages(processed.sort((a, b) => new Date(a.sent_at).getTime() - new Date(b.sent_at).getTime()));
    } catch (err) {}
  };

  useEffect(() => {
    if (messages.length > 0) {
        performDecryption(messages.map(m => ({ ...m, forceRefresh: true })));
    }
  }, [language]);

  useEffect(() => {
    if (!recipient) return;

    const handleHistory = (payload: string) => {
      try {
        const raw = JSON.parse(payload);
        setMessages(raw.sort((a: any, b: any) => new Date(a.sent_at).getTime() - new Date(b.sent_at).getTime()));
        performDecryption(raw);
      } catch (e) {}
    };

    const handleSyncId = (id: string) => {
        const realId = parseInt(id, 10);
        if (!isNaN(realId)) {
          setMessages(prev => prev.map(msg => {
            if (msg.sender_id === currentUserId && typeof msg.id === 'number' && msg.id > 1000000000000) {
              localStorage.setItem(PLAINTEXT_CACHE_PREFIX + realId, msg.content);
              return { ...msg, id: realId };
            }
            return msg;
          }));
        }
        send('GET_CHATS'); 
    };

    const handleNewMsg = (s: string) => { if (s === recipient) loadHistory(); };

    on('HISTORY', handleHistory);
    on('GROUP_HISTORY', handleHistory);
    on('SENT', handleSyncId);
    on('GROUP_MESSAGE_SENT', handleSyncId);
    on('MESSAGE_UPDATED', loadHistory);
    on('GROUP_NEW_MESSAGE', loadHistory);
    on('NEW_MESSAGE', handleNewMsg);

    return () => {
      off('HISTORY', handleHistory);
      off('GROUP_HISTORY', handleHistory);
      off('SENT', handleSyncId);
      off('GROUP_MESSAGE_SENT', handleSyncId);
      off('MESSAGE_UPDATED', loadHistory);
      off('GROUP_NEW_MESSAGE', loadHistory);
      off('NEW_MESSAGE', handleNewMsg);
    };
  }, [recipient, chatInfo.id, t]);

  const handleSend = async (text: string) => {
    if (!text.trim()) return;
    try {
      const replyPart = replyMsg ? `REPLY_TO ${replyMsg.id} ` : "";
      if (chatInfo.type === 'group') {
        const enc = await encryptGroupMessage(chatInfo.id, text);
        send(`SEND_GROUP ${chatInfo.id} ${replyPart}${enc}`);
      } else {
        const enc = await encryptForUser(text, recipient);
        send(`SEND ${recipient} ${replyPart}${enc}`);
      }
      const tempId = Date.now();
      localStorage.setItem(PLAINTEXT_CACHE_PREFIX + tempId, text);
      setMessages(prev => [...prev, { id: tempId, sender_id: currentUserId, content: text, sent_at: new Date().toISOString(), deleted: false, reply_to_id: replyMsg?.id, isDecrypted: true, rawContent: text }]);
      setReplyMsg(null);
      send('GET_CHATS');
    } catch (err) { toast.error(t('errors.encryptionFailed')); }
  };

  const handleEdit = async (msgId: number, newContent: string) => {
    try {
      const enc = chatInfo.type === 'group' ? await encryptGroupMessage(chatInfo.id, newContent) : await encryptForUser(newContent, recipient);
      send(`EDIT_MESSAGE ${msgId} ${enc}`);
      setMessages(prev => prev.map(m => m.id === msgId ? { ...m, content: newContent, edited_at: new Date().toISOString(), rawContent: newContent } : m));
      localStorage.setItem(PLAINTEXT_CACHE_PREFIX + msgId, newContent);
      setEditMsg(null);
      send('GET_CHATS');
    } catch (err) { toast.error(t('errors.encryptionFailed')); }
  };

  const handleDelete = (id: number) => {
    send(`DELETE_MESSAGE ${id}`);
    setMessages(prev => prev.map(m => m.id === id ? { ...m, deleted: true, content: t('chat.deletedMessage'), isSystem: true } : m));
    setContextMenu(null);
    send('GET_CHATS');
  };

  const handleScrollToMessage = (msgId: number) => {
    const element = document.getElementById(`message-${msgId}`);
    if (element) {
      element.scrollIntoView({ behavior: 'smooth', block: 'center' });
      setHighlightedMsgId(msgId);
      setTimeout(() => setHighlightedMsgId(null), 2000);
    } else {
      toast.error("Сообщение слишком старое и не загружено");
    }
  };

  useEffect(() => { messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' }); }, [messages]);

  useEffect(() => {
    const handleClick = () => setContextMenu(null);
    document.addEventListener('click', handleClick);
    return () => document.removeEventListener('click', handleClick);
  }, []);

  return (
    <div className="flex flex-col h-full bg-background" onClick={() => setContextMenu(null)}>
      {/* HEADER */}
      <div 
        className={cn("border-b px-4 py-3 flex items-center gap-3", chatInfo.type === 'group' && "cursor-pointer hover:bg-accent/50 transition-colors")}
        onClick={() => chatInfo.type === 'group' && setIsGroupSettingsOpen(true)}
      >
        <div className="w-10 h-10 rounded-full bg-primary/10 overflow-hidden shrink-0">
          {chatInfo.avatar ? <img src={chatInfo.avatar} className="w-full h-full object-cover" /> : <div className="w-full h-full flex items-center justify-center font-bold text-primary">{chatInfo.name[0]}</div>}
        </div>
        <div>
          <h2 className="font-semibold">{chatInfo.name}</h2>
          <p className="text-xs text-muted-foreground">{chatInfo.status}</p>
        </div>
      </div>

      <div className="flex-1 overflow-y-auto p-4 space-y-4" onClick={(e) => e.stopPropagation()}>
        {messages.map((msg) => {
          const isOwn = msg.sender_id === currentUserId;
          const isSystem = msg.isSystem || msg.deleted || msg.content === t('chat.decryptionError') || msg.content === t('chat.encryptedMessage');
          const parentMsg = msg.reply_to_id ? messages.find(m => m.id === msg.reply_to_id) : null;

          return (
            <div 
              key={msg.id} 
              id={`message-${msg.id}`}
              className={cn("flex flex-col", isOwn ? "items-end" : "items-start")}
            >
              {chatInfo.type === 'group' && !isOwn && (
                <div className="flex items-center gap-2 mb-1 ml-1">
                  <div className="w-5 h-5 rounded-full bg-primary/20 flex items-center justify-center overflow-hidden shrink-0">
                    {msg.sender_avatar ? (
                        <img src={getServerUrl(msg.sender_avatar)} className="w-full h-full object-cover" />
                    ) : (
                        <span className="text-[10px] font-bold text-primary">{(msg.sender_name || msg.sender_login || '?')[0]}</span>
                    )}
                  </div>
                  <span className="text-[11px] font-semibold text-primary/80">{msg.sender_name || msg.sender_login || 'User'}</span>
                </div>
              )}

              <div 
                onMouseEnter={() => setTooltipMsg(msg)} onMouseLeave={() => setTooltipMsg(null)}
                onContextMenu={(e) => { e.preventDefault(); setContextMenu({ x: e.clientX, y: e.clientY, message: msg }); }}
                className={cn(
                  "max-w-[75%] rounded-lg px-4 py-2 shadow-sm relative transition-all duration-500",
                  isOwn ? "bg-primary text-primary-foreground" : "bg-muted",
                  isSystem && "italic opacity-70",
                  highlightedMsgId === msg.id && "ring-4 ring-offset-2 ring-primary scale-[1.02]"
                )}
              >
                {msg.reply_to_id && (
                  <div 
                    onClick={() => handleScrollToMessage(msg.reply_to_id!)}
                    className={cn(
                      "mb-2 p-2 rounded text-xs border-l-4 truncate max-w-full cursor-pointer hover:opacity-80 transition-opacity",
                      isOwn ? "bg-white/10 border-white/40" : "bg-black/5 border-primary/40"
                    )}
                  >
                    <p className="font-bold opacity-70">{t('chat.replyingTo')}</p>
                    <p className="truncate">{parentMsg ? parentMsg.content : "..."}</p>
                  </div>
                )}
                
                <p className="text-sm whitespace-pre-wrap">{msg.content}</p>
                <div className="flex items-center justify-end gap-1 mt-1">
                  {msg.edited_at && <span className="text-[10px] opacity-70">{t('chat.edited')}</span>}
                  <span className="text-[10px] opacity-70 block text-right">
                    {new Date(msg.sent_at).toLocaleTimeString(language === 'ru' ? 'ru-RU' : 'en-GB', { hour: '2-digit', minute: '2-digit', hour12: false })}
                  </span>
                </div>
                {tooltipMsg?.id === msg.id && (
                  <div className="absolute bottom-full mb-2 left-1/2 -translate-x-1/2 bg-black text-white text-[10px] rounded px-2 py-1 z-10 whitespace-nowrap">
                    <div>{new Date(msg.sent_at).toLocaleString(language === 'ru' ? 'ru-RU' : 'en-GB', { hour12: false })}</div>
                    {msg.edited_at && <div className="opacity-70 border-t border-white/20 mt-1 pt-1">{t('chat.edited')}: {new Date(msg.edited_at).toLocaleString(language === 'ru' ? 'ru-RU' : 'en-GB', { hour12: false })}</div>}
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
        disabled={!isReady} 
        editMsg={editMsg} 
        replyMsg={replyMsg} 
        onCancelEdit={() => {setEditMsg(null); setReplyMsg(null);}} 
        onReplyClick={() => {
          if (replyMsg) handleScrollToMessage(replyMsg.id);
          else if (editMsg) handleScrollToMessage(editMsg.id);
        }}
      />
      
      {contextMenu && (
        <div className="fixed z-50 bg-popover border rounded shadow-md py-1 text-sm" style={{ left: contextMenu.x, top: contextMenu.y }}>
          {!contextMenu.message.deleted && (
              <>
                <button className="w-full px-4 py-2 text-left hover:bg-accent" onClick={() => { setReplyMsg(contextMenu.message); setContextMenu(null); }}>{t('chat.reply')}</button>
                {/* Теперь редактировать можно только свои сообщения */}
                {contextMenu.message.sender_id === currentUserId && (
                    <button className="w-full px-4 py-2 text-left hover:bg-accent" onClick={() => { setEditMsg(contextMenu.message); setContextMenu(null); }}>{t('chat.edit')}</button>
                )}
                <button className="w-full px-4 py-2 text-left hover:bg-accent text-destructive" onClick={() => handleDelete(contextMenu.message.id)}>{t('chat.delete')}</button>
              </>
          )}
        </div>
      )}
      {isGroupSettingsOpen && <GroupSettingsDialog isOpen={isGroupSettingsOpen} onClose={() => setIsGroupSettingsOpen(false)} groupId={chatInfo.id} groupName={chatInfo.name} groupAvatar={chatInfo.avatar} />}
    </div>
  );
};