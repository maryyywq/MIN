import React from 'react';
import { cn } from '@/lib/utils';

interface ChatListProps {
  chats: {
    id: number;
    name: string;
    avatar?: string;
  }[];
  selectedChatId: number | null;
  onSelectChat: (id: number) => void;
}

export const ChatList: React.FC<ChatListProps> = ({ chats, selectedChatId, onSelectChat }) => {
  return (
    <div className="h-full overflow-y-auto py-2">
      {chats.map(chat => (
        <div
          key={chat.id}
          className={cn(
            "flex items-center gap-3 px-4 py-3 mx-2 rounded-lg cursor-pointer transition-colors",
            selectedChatId === chat.id 
              ? "bg-accent text-accent-foreground" 
              : "hover:bg-muted"
          )}
          onClick={() => onSelectChat(chat.id)}
        >
          <div className="w-10 h-10 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden">
            {chat.avatar ? (
              <img src={chat.avatar} alt="" className="w-full h-full object-cover" />
            ) : (
              <span className="text-sm font-medium text-primary">
                {chat.name?.[0]?.toUpperCase() || '?'}
              </span>
            )}
          </div>
          <div className="flex-1 min-w-0">
            <p className="font-medium truncate">{chat.name}</p>
          </div>
        </div>
      ))}
    </div>
  );
};