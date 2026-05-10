import React, { useState, useEffect, useRef, useMemo } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { MessageInput } from './MessageInput';
import { cn, getServerUrl } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';
import toast from 'react-hot-toast';
import { GroupSettingsDialog } from './GroupSettingsDialog';
import { FileIcon, Download, Loader2 } from 'lucide-react';
import { fileEncryption } from '@/services/fileEncryption';

interface Message {
  id: number;
  sender_id: number;
  content: string;
  sent_at: string;
  edited_at?: string;
  deleted: boolean;
  reply_to_id?: number;
  sender_login?: string;
  sender_name?: string;
  sender_avatar?: string;
  isSystem?: boolean;
  isDecrypted?: boolean;
  rawContent?: string;
  forceRefresh?: boolean;
  reactions?: { emoji: string; user_id: number }[];
}

interface ChatAreaProps {
  recipient: string;
  currentUserId: number;
  contacts: any[];
}

const PLAINTEXT_CACHE_PREFIX = 'plaintext_';
const QUICK_EMOJIS = ['👍', '❤️', '😂', '😮', '😢', '🔥', '💩', '🖕'];

const decryptedImagesCache = new Map<number, string>();

const AutoDecryptImage: React.FC<{ filename: string; encryptedBase64: string; keyBase64: string; nonceBase64: string; msgId: number }> = ({ filename, encryptedBase64, keyBase64, nonceBase64, msgId }) => {
  const [src, setSrc] = useState<string | null>(decryptedImagesCache.get(msgId) || null);
  const [error, setError] = useState(false);

  useEffect(() => {
    let isMounted = true;

    if (!src && !error) {
      fileEncryption.decryptFile(encryptedBase64, keyBase64, nonceBase64)
        .then(blob => {
          if (!isMounted) return;
          const url = URL.createObjectURL(blob);
          decryptedImagesCache.set(msgId, url);
          setSrc(url);
        })
        .catch(() => {
          if (isMounted) setError(true);
        });
    }

    return () => {
      isMounted = false;
    };
  }, [encryptedBase64, keyBase64, nonceBase64, msgId, src, error]);

  if (error) {
    return <div className="text-xs text-destructive border border-destructive p-2 rounded">Ошибка загрузки изображения</div>;
  }

  if (!src) {
    return (
      <div className="w-[200px] h-[150px] bg-black/10 dark:bg-white/10 animate-pulse flex items-center justify-center rounded border border-border/30">
        <Loader2 className="h-6 w-6 animate-spin text-muted-foreground" />
      </div>
    );
  }

  return (
    <img 
      src={src} 
      alt={filename} 
      className="max-w-[250px] max-h-[250px] object-cover rounded cursor-pointer border border-border/50 hover:opacity-90 transition-opacity" 
      onClick={(e) => {
        e.stopPropagation();
        const a = document.createElement('a');
        a.href = src;
        a.download = filename;
        a.click();
      }} 
      title="Нажмите, чтобы сохранить" 
    />
  );
};

export const ChatArea: React.FC<ChatAreaProps> = ({ recipient, currentUserId, contacts }) => {
  const [messages, setMessages] = useState<Message[]>([]);
  const { send, on, off } = useSocket();
  const { encryptForUser, isReady, getPublicKeyForUser } = useE2EE();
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
      
      if (isToday) statusText = `${t('chat.lastSeen')} ${t('chat.todayAt')} ${timeStr}`;
      else if (isYesterday) statusText = `${t('chat.lastSeen')} ${t('chat.yesterdayAt')} ${timeStr}`;
      else {
        const dateStr = date.toLocaleDateString(locale, { day: '2-digit', month: '2-digit' });
        statusText = `${t('chat.lastSeen')} ${dateStr} ${t('chat.at')} ${timeStr}`;
      }
    }

    return { type: 'private', id: contact?.id || 0, name: contact?.name || contact?.username || recipient || '...', avatar: contact?.avatar, status: statusText };
  }, [recipient, contacts, t, language]);

  const loadHistory = () => {
    if (chatInfo.type === 'group') send(`GROUP_HISTORY ${chatInfo.id} 50`);
    else send(`HISTORY ${recipient} 50`);
  };

  useEffect(() => { setMessages([]); loadHistory(); }, [recipient]);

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
          const metaMatch = content.match(/^\[E2E_META:(.+?)\]([\s\S]*)$/);
          if (metaMatch) {
            const [, encMeta, fileB64] = metaMatch;
            let decMeta = "";
            
            if (chatInfo.type === 'group') {
                decMeta = await decryptGroupMessage(chatInfo.id, encMeta);
            } else {
                if (msg.sender_id === currentUserId) {
                    decMeta = localStorage.getItem('meta_' + msg.id) || "";
                } else if (otherKey) {
                    // @ts-ignore
                    const { e2ee } = await import('@/services/e2ee');
                    decMeta = e2ee.decryptMessage(encMeta, otherKey);
                }
            }
            
            if (decMeta && decMeta !== encMeta) {
                const [name, mime, size, nonce, key] = decMeta.split('|');
                content = `[E2E_FILE:${name}:${mime}:${size}:${nonce}:${key}]${fileB64}`;
            } else {
                content = `🔒 ${t('chat.encryptedMessage')} (${t('chat.attachment')})`;
                isSystem = true;
            }
          } else {
            if (chatInfo.type === 'group') {
              if (groupKey) {
                  const dec = await decryptGroupMessage(chatInfo.id, content);
                  if (dec === content) { content = t('chat.encryptedMessage'); isSystem = true; }
                  else content = dec;
              }
              else { content = t('chat.encryptedMessage'); isSystem = true; }
            } else {
              if (msg.sender_id === currentUserId) {
                const cached = localStorage.getItem(PLAINTEXT_CACHE_PREFIX + msg.id);
                content = cached || t('chat.encryptedMessage');
                if (!cached) isSystem = true;
              } else if (otherKey) {
                // @ts-ignore
                const { e2ee } = await import('@/services/e2ee');
                const dec = e2ee.decryptMessage(content, otherKey);
                if (dec === content) { content = t('chat.encryptedMessage'); isSystem = true; }
                else content = dec;
              } else { content = t('chat.encryptedMessage'); isSystem = true; }
            }
          }
        } catch (e) { 
            content = msg.content.startsWith('[E2E_META:') ? `🔒 ${t('chat.encryptedMessage')} (${t('chat.attachment')})` : t('chat.decryptionError'); 
            isSystem = true; 
        }
        
        return { ...msg, content, isSystem, isDecrypted: true, rawContent: msg.rawContent || msg.content, forceRefresh: false };
      }));

      setMessages(processed.sort((a, b) => new Date(a.sent_at).getTime() - new Date(b.sent_at).getTime()));
    } catch (err) {}
  };

  useEffect(() => {
    if (messages.length > 0) performDecryption(messages.map(m => ({ ...m, forceRefresh: true })));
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
              if (msg.content.startsWith('[E2E_FILE:')) {
                  const fileMatch = msg.content.match(/^\[E2E_FILE:(.+?):(.*?):(\d+):(.+?):(.+?)\]/);
                  if (fileMatch) {
                      const metadata = `${fileMatch[1]}|${fileMatch[2]}|${fileMatch[3]}|${fileMatch[4]}|${fileMatch[5]}`;
                      localStorage.setItem('meta_' + realId, metadata);
                      localStorage.removeItem('meta_' + msg.id);
                  }
              } else {
                  localStorage.setItem(PLAINTEXT_CACHE_PREFIX + realId, msg.content);
                  localStorage.removeItem(PLAINTEXT_CACHE_PREFIX + msg.id);
              }
              return { ...msg, id: realId };
            }
            return msg;
          }));
        }
        send('GET_CHATS'); 
    };

    const handleNewMsg = (s: string) => { if (s === recipient) loadHistory(); };

    const handleKeyUpdate = (payload: string) => {
        if (chatInfo.type === 'group' && chatInfo.id === parseInt(payload)) {
             setTimeout(() => loadHistory(), 500); 
        }
    };

    on('HISTORY', handleHistory);
    on('GROUP_HISTORY', handleHistory);
    on('SENT', handleSyncId);
    on('GROUP_MESSAGE_SENT', handleSyncId);
    on('MESSAGE_UPDATED', loadHistory);
    on('GROUP_NEW_MESSAGE', loadHistory);
    on('NEW_MESSAGE', handleNewMsg);
    on('GROUP_KEY_UPDATED', handleKeyUpdate); 

    return () => {
      off('HISTORY', handleHistory);
      off('GROUP_HISTORY', handleHistory);
      off('SENT', handleSyncId);
      off('GROUP_MESSAGE_SENT', handleSyncId);
      off('MESSAGE_UPDATED', loadHistory);
      off('GROUP_NEW_MESSAGE', loadHistory);
      off('NEW_MESSAGE', handleNewMsg);
      off('GROUP_KEY_UPDATED', handleKeyUpdate);
    };
  }, [recipient, chatInfo.id, t]);

  const handleSend = async (text: string) => {
    if (!text.trim()) return;
    try {
      const replyPart = replyMsg ? `REPLY_TO ${replyMsg.id} ` : "";
      let finalPayload = text;
      const tempId = Date.now();

      const fileMatch = text.match(/^\[E2E_FILE:(.+?):(.*?):(\d+):(.+?):(.+?)\]([\s\S]*)$/);
      
      if (fileMatch) {
          const [, name, mime, size, nonce, key, fileB64] = fileMatch;
          const metadata = `${name}|${mime}|${size}|${nonce}|${key}`;
          
          if (chatInfo.type === 'group') {
              const encMeta = await encryptGroupMessage(chatInfo.id, metadata);
              finalPayload = `[E2E_META:${encMeta}]${fileB64}`;
          } else {
              const encMeta = await encryptForUser(metadata, recipient);
              finalPayload = `[E2E_META:${encMeta}]${fileB64}`;
          }
          localStorage.setItem('meta_' + tempId, metadata);
      } else {
          if (chatInfo.type === 'group') {
              finalPayload = await encryptGroupMessage(chatInfo.id, text);
          } else {
              finalPayload = await encryptForUser(text, recipient);
          }
          localStorage.setItem(PLAINTEXT_CACHE_PREFIX + tempId, text);
      }

      if (chatInfo.type === 'group') {
          send(`SEND_GROUP ${chatInfo.id} ${replyPart}${finalPayload}`);
      } else {
          send(`SEND ${recipient} ${replyPart}${finalPayload}`);
      }
      
      setMessages(prev => [...prev, { id: tempId, sender_id: currentUserId, content: text, sent_at: new Date().toISOString(), deleted: false, reply_to_id: replyMsg?.id, isDecrypted: true, rawContent: text, reactions: [] }]);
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
    setMessages(prev => prev.map(m => m.id === id ? { ...m, deleted: true, content: t('chat.deletedMessage'), isSystem: true, reactions: [] } : m));
    setContextMenu(null);
    send('GET_CHATS');
  };

  const handleReact = (msgId: number, emoji: string) => {
    send(`REACT ${msgId} ${emoji}`);
    setMessages(prev => prev.map(m => {
      if (m.id === msgId) {
        const currentReactions = m.reactions || [];
        const hasReacted = currentReactions.some(r => r.user_id === currentUserId && r.emoji === emoji);
        let newReactions;
        if (hasReacted) newReactions = currentReactions.filter(r => !(r.user_id === currentUserId && r.emoji === emoji));
        else newReactions = [...currentReactions, { emoji, user_id: currentUserId }];
        return { ...m, reactions: newReactions };
      }
      return m;
    }));
  };

  const handleScrollToMessage = (msgId: number) => {
    const element = document.getElementById(`message-${msgId}`);
    if (element) {
      element.scrollIntoView({ behavior: 'smooth', block: 'center' });
      setHighlightedMsgId(msgId);
      setTimeout(() => setHighlightedMsgId(null), 2000);
    } else toast.error("Сообщение не найдено");
  };

  const renderMessageContent = (msgId: number, content: string) => {
    const fileMatch = content.match(/^\[E2E_FILE:(.+?):(.*?):(\d+):(.+?):(.+?)\]([\s\S]*)$/);
    if (fileMatch) {
      const [, filename, mimeType, sizeStr, nonce, key, encryptedBase64] = fileMatch;
      const sizeMB = (parseInt(sizeStr) / (1024 * 1024)).toFixed(2);

      if (mimeType.startsWith('image/')) {
        return <AutoDecryptImage filename={filename} encryptedBase64={encryptedBase64} keyBase64={key} nonceBase64={nonce} msgId={msgId} />;
      } else {
        const handleDecryptAndDownload = async (e: React.MouseEvent) => {
          e.stopPropagation();
          const toastId = toast.loading("Расшифровка файла...");
          try {
            const blob = await fileEncryption.decryptFile(encryptedBase64, key, nonce);
            const blobUrl = URL.createObjectURL(blob);
            const a = document.createElement('a'); a.href = blobUrl; a.download = filename;
            document.body.appendChild(a); a.click(); document.body.removeChild(a);
            URL.revokeObjectURL(blobUrl);
            toast.success("Файл скачан", { id: toastId });
          } catch (err) { toast.error("Ошибка расшифровки файла", { id: toastId }); }
        };

        return (
          <div className="flex items-center gap-3 p-3 bg-black/5 dark:bg-white/5 rounded cursor-pointer hover:bg-black/10 dark:hover:bg-white/10 transition-colors border border-border/50" onClick={handleDecryptAndDownload} title="Нажмите, чтобы расшифровать и скачать">
            <div className="bg-primary/20 text-primary p-2 rounded-full"><FileIcon className="h-5 w-5" /></div>
            <div className="overflow-hidden">
              <p className="font-medium text-sm truncate max-w-[200px]">{filename}</p>
              <p className="text-xs text-muted-foreground mt-0.5 flex items-center gap-1">{sizeMB} MB</p>
            </div>
          </div>
        );
      }
    }
    return <p className="text-sm whitespace-pre-wrap">{content}</p>;
  };

  useEffect(() => { messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' }); }, [messages]);

  useEffect(() => {
    const handleClick = () => setContextMenu(null);
    document.addEventListener('click', handleClick);
    return () => document.removeEventListener('click', handleClick);
  }, []);

  return (
    <div className="flex flex-col h-full bg-background" onClick={() => setContextMenu(null)}>
      <div className={cn("border-b px-4 py-3 flex items-center gap-3", chatInfo.type === 'group' && "cursor-pointer hover:bg-accent/50 transition-colors")} onClick={() => chatInfo.type === 'group' && setIsGroupSettingsOpen(true)}>
        <div className="w-10 h-10 rounded-full bg-primary/10 overflow-hidden shrink-0">
          {chatInfo.avatar ? <img src={getServerUrl(chatInfo.avatar)} className="w-full h-full object-cover" /> : <div className="w-full h-full flex items-center justify-center font-bold text-primary">{chatInfo.name[0]}</div>}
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

          const reactionGroups = msg.reactions?.reduce((acc: any, r: any) => {
            if (!acc[r.emoji]) acc[r.emoji] = { count: 0, me: false };
            acc[r.emoji].count++;
            if (r.user_id === currentUserId) acc[r.emoji].me = true;
            return acc;
          }, {});

          return (
            <div key={msg.id} id={`message-${msg.id}`} className={cn("flex flex-col", isOwn ? "items-end" : "items-start")}>
              {chatInfo.type === 'group' && !isOwn && (
                <div className="flex items-center gap-2 mb-1 ml-1">
                  <div className="w-5 h-5 rounded-full bg-primary/20 flex items-center justify-center overflow-hidden shrink-0">
                    {msg.sender_avatar ? <img src={getServerUrl(msg.sender_avatar)} className="w-full h-full object-cover" /> : <span className="text-[10px] font-bold text-primary">{(msg.sender_name || msg.sender_login || '?')[0]}</span>}
                  </div>
                  <span className="text-[11px] font-semibold text-primary/80">{msg.sender_name || msg.sender_login || 'User'}</span>
                </div>
              )}

              <div onMouseEnter={() => setTooltipMsg(msg)} onMouseLeave={() => setTooltipMsg(null)} onContextMenu={(e) => { e.preventDefault(); setContextMenu({ x: e.clientX, y: e.clientY, message: msg }); }} className={cn("max-w-[75%] rounded-lg px-4 py-2 shadow-sm relative transition-all duration-500", isOwn ? "bg-primary text-primary-foreground" : "bg-muted", isSystem && "italic opacity-70", highlightedMsgId === msg.id && "ring-4 ring-offset-2 ring-primary scale-[1.02]")}>
                {msg.reply_to_id && (
                  <div onClick={() => handleScrollToMessage(msg.reply_to_id!)} className={cn("mb-2 p-2 rounded text-xs border-l-4 truncate max-w-full cursor-pointer hover:opacity-80 transition-opacity", isOwn ? "bg-white/10 border-white/40" : "bg-black/5 border-primary/40")}>
                    <p className="font-bold opacity-70">{t('chat.replyingTo')}</p>
                    <p className="truncate">{parentMsg?.content.startsWith('[E2E_FILE:') || parentMsg?.content.startsWith('[E2E_META:') ? `📎 ${t('chat.attachment')}` : parentMsg?.content || "..."}</p>
                  </div>
                )}
                
                {renderMessageContent(msg.id, msg.content)}
                
                <div className="flex items-center justify-end gap-1 mt-1">
                  {msg.edited_at && <span className="text-[10px] opacity-70">{t('chat.edited')}</span>}
                  <span className="text-[10px] opacity-70 block text-right">{new Date(msg.sent_at).toLocaleTimeString(language === 'ru' ? 'ru-RU' : 'en-GB', { hour: '2-digit', minute: '2-digit', hour12: false })}</span>
                </div>

                {reactionGroups && Object.keys(reactionGroups).length > 0 && !msg.deleted && (
                  <div className={cn("flex flex-wrap gap-1 mt-1", isOwn ? "justify-end" : "justify-start")}>
                    {Object.entries(reactionGroups).map(([emoji, data]: any) => (
                      <button key={emoji} onClick={(e) => { e.stopPropagation(); handleReact(msg.id, emoji); }} className={cn("text-[11px] px-1.5 py-0.5 rounded-full flex items-center gap-1 transition-transform hover:scale-105", data.me ? (isOwn ? "bg-white/30 border border-white/40" : "bg-primary/20 text-primary border border-primary/30") : (isOwn ? "bg-black/10 border border-transparent" : "bg-black/5 text-foreground border border-transparent"))}>
                        <span>{emoji}</span><span className="opacity-80 font-semibold">{data.count}</span>
                      </button>
                    ))}
                  </div>
                )}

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

      <MessageInput onSend={editMsg ? (text) => handleEdit(editMsg.id, text) : handleSend} disabled={!isReady} editMsg={editMsg} replyMsg={replyMsg} onCancelEdit={() => {setEditMsg(null); setReplyMsg(null);}} onReplyClick={() => { if (replyMsg) handleScrollToMessage(replyMsg.id); else if (editMsg) handleScrollToMessage(editMsg.id); }} />
      
      {contextMenu && (
        <div className="fixed z-50 bg-popover border rounded shadow-md text-sm" style={{ left: contextMenu.x, top: contextMenu.y }}>
          {!contextMenu.message.deleted && (
              <>
                <div className="flex gap-2 p-2 border-b bg-muted/30">
                  {QUICK_EMOJIS.map(e => (
                    <button key={e} onClick={(ev) => { ev.stopPropagation(); handleReact(contextMenu.message.id, e); setContextMenu(null); }} className="hover:scale-125 transition-transform text-lg">{e}</button>
                  ))}
                </div>
                
                {contextMenu.message.content.match(/^\[E2E_FILE:(.+?):(.*?):(\d+):(.+?):(.+?)\]([\s\S]*)$/) && (
                  <button className="w-full px-4 py-2 text-left hover:bg-accent flex items-center gap-2" onClick={() => {
                    const match = contextMenu.message.content.match(/^\[E2E_FILE:(.+?):(.*?):(\d+):(.+?):(.+?)\]([\s\S]*)$/);
                    if (match) {
                        const [, filename, mimeType, , nonce, key, encryptedBase64] = match;
                        const toastId = toast.loading("Расшифровка файла...");
                        fileEncryption.decryptFile(encryptedBase64, key, nonce).then(blob => {
                            const a = document.createElement('a');
                            a.href = URL.createObjectURL(blob);
                            a.download = filename;
                            a.click();
                            toast.success("Файл скачан", { id: toastId });
                        }).catch(() => toast.error("Ошибка", { id: toastId }));
                    }
                    setContextMenu(null);
                  }}>
                    <Download className="h-4 w-4" /> 
                    {contextMenu.message.content.match(/^\[E2E_FILE:(.+?):image/i) ? t('chat.saveImage') : t('chat.downloadFile')}
                  </button>
                )}

                <button className="w-full px-4 py-2 text-left hover:bg-accent" onClick={() => { setReplyMsg(contextMenu.message); setContextMenu(null); }}>{t('chat.reply')}</button>
                {contextMenu.message.sender_id === currentUserId && !contextMenu.message.content.startsWith('[E2E_FILE:') && (
                    <button className="w-full px-4 py-2 text-left hover:bg-accent" onClick={() => { setEditMsg(contextMenu.message); setContextMenu(null); }}>{t('chat.edit')}</button>
                )}
                <button className="w-full px-4 py-2 text-left hover:bg-accent text-destructive" onClick={() => handleDelete(contextMenu.message.id)}>{t('chat.delete')}</button>
              </>
          )}
          {contextMenu.message.deleted && <div className="px-4 py-2 text-muted-foreground italic text-xs">Нет доступных действий</div>}
        </div>
      )}
      {isGroupSettingsOpen && <GroupSettingsDialog isOpen={isGroupSettingsOpen} onClose={() => setIsGroupSettingsOpen(false)} groupId={chatInfo.id} groupName={chatInfo.name} groupAvatar={chatInfo.avatar} />}
    </div>
  );
};