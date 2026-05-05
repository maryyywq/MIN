import React, { useState, useEffect, useRef } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { MessageInput } from './MessageInput';
import { cn } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';
import type { Message } from '@/types';

interface ChatAreaProps {
  recipient: string;
  currentUser: string;
}

export const ChatArea: React.FC<ChatAreaProps> = ({ recipient, currentUser }) => {
  const [messages, setMessages] = useState<Message[]>([]);
  const { send, on, off } = useSocket();
  const { encryptForUser, decryptFromUser } = useE2EE();
  const messagesEndRef = useRef<HTMLDivElement>(null);
  const { t } = useLanguage();

  useEffect(() => {
    send(`HISTORY ${recipient} 50`);

    const handleOk = async (payload: string, multiline?: string) => {
      if (payload.startsWith('History follows:') && multiline) {
        try {
          const history: Message[] = JSON.parse(multiline);
          // Расшифровываем сообщения
          const decryptedHistory = await Promise.all(
            history.map(async (msg) => {
              try {
                const sender = msg.sender_id === 0 ? currentUser : recipient;
                const decrypted = await decryptFromUser(msg.content, sender);
                return { ...msg, content: decrypted };
              } catch {
                return { ...msg, content: '[encrypted]' };
              }
            })
          );
          setMessages(decryptedHistory.reverse());
        } catch (e) {
          console.error('Failed to parse history', e);
        }
      }
    };

    on('OK', handleOk);
    return () => off('OK');
  }, [recipient, send, on, off, currentUser, decryptFromUser]);

  const handleSend = async (text: string) => {
    try {
      const encrypted = await encryptForUser(text, recipient);
      send(`SEND ${recipient} ${encrypted}`);
      
      const optimisticMsg: Message = {
        id: Date.now(),
        sender_id: 0,
        content: text,
        sent_at: new Date().toISOString(),
        deleted: false,
      };
      setMessages(prev => [...prev, optimisticMsg]);
    } catch (err) {
      console.error('Failed to encrypt message', err);
    }
  };

  useEffect(() => {
    messagesEndRef.current?.scrollIntoView({ behavior: 'smooth' });
  }, [messages]);

  return (
    <div className="flex flex-col h-full bg-background">
      <div className="border-b px-4 py-3">
        <h2 className="font-semibold">{recipient}</h2>
        <p className="text-xs text-muted-foreground">{t('chat.online')}</p>
      </div>
      <div className="flex-1 overflow-y-auto p-4 space-y-4">
        {messages.map((msg) => {
          const isOwn = msg.sender_id === 0;
          return (
            <div key={msg.id} className={cn("flex", isOwn ? "justify-end" : "justify-start")}>
              <div className={cn(
                "max-w-[75%] rounded-lg px-4 py-2 shadow-sm",
                isOwn 
                  ? "bg-primary text-primary-foreground" 
                  : "bg-muted"
              )}>
                <p className="text-sm">{msg.content}</p>
                <span className="text-[10px] opacity-70 block text-right mt-1">
                  {new Date(msg.sent_at).toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })}
                </span>
              </div>
            </div>
          );
        })}
        <div ref={messagesEndRef} />
      </div>
      <MessageInput onSend={handleSend} disabled={!recipient} />
    </div>
  );
};