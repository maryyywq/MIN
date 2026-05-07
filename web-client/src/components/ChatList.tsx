import React from 'react';
import { cn } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';

interface ChatListProps {
  chats: {
    id: number;
    name: string;
    avatar?: string;
    lastMessage?: {
      content: string;
      sentAt: string;
    };
    chatType?: string;
  }[];
  selectedChatId: number | null;
  onSelectChat: (id: number) => void;
}

export const ChatList: React.FC<ChatListProps> = ({ chats, selectedChatId, onSelectChat }) => {
  const { t } = useLanguage();

  const formatTime = (dateStr: string) => {
    if (!dateStr) return '';
    const date = new Date(dateStr);
    if (isNaN(date.getTime())) return '';
    const now = new Date();
    const diffDays = Math.floor((now.getTime() - date.getTime()) / (1000 * 60 * 60 * 24));
    if (diffDays === 0) return date.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit', hour12: false });
    if (diffDays === 1) return t('chat.yesterday');
    return date.toLocaleDateString([], { day: 'numeric', month: 'short' });
  };

  return (
    <div className="h-full overflow-y-auto py-2">
      {chats.map(chat => {
        const uniqueKey = `${chat.chatType || 'private'}-${chat.id}`;
        return (
          <div
            key={uniqueKey}
            className={cn(
              "flex items-start gap-3 px-4 py-3 mx-2 rounded-lg cursor-pointer transition-colors",
              selectedChatId === chat.id
                ? "bg-accent text-accent-foreground"
                : "hover:bg-muted"
            )}
            onClick={() => onSelectChat(chat.id)}
          >
            <div className="w-10 h-10 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden shrink-0">
              {chat.avatar ? (
                <img src={chat.avatar} alt="" className="w-full h-full object-cover" />
              ) : (
                <span className="text-sm font-medium text-primary">
                  {chat.name?.[0]?.toUpperCase() || '?'}
                </span>
              )}
            </div>
            <div className="flex-1 min-w-0">
              <div className="flex justify-between items-baseline">
                <p className="font-medium truncate">{chat.name}</p>
                {chat.lastMessage && (
                  <span className="text-xs text-muted-foreground ml-2 shrink-0">
                    {formatTime(chat.lastMessage.sentAt)}
                  </span>
                )}
              </div>
              {chat.lastMessage && (
                <p className="text-sm text-muted-foreground truncate mt-0.5">
                  {chat.lastMessage.content}
                </p>
              )}
            </div>
          </div>
        );
      })}
    </div>
  );
};