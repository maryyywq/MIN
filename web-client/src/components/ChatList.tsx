import React from 'react';
import { cn } from '@/lib/utils';

interface ChatListProps {
  chats: { id: number; name: string; status: 'online' | 'offline' | 'away' | 'busy' }[];
  selectedChatId: number | null;
  onSelectChat: (id: number) => void;
}

const statusColors = {
  online: 'bg-green-500',
  offline: 'bg-gray-400',
  away: 'bg-yellow-500',
  busy: 'bg-red-500',
};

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
          <div className="relative">
            <div className="w-10 h-10 rounded-full bg-primary/10 flex items-center justify-center text-primary font-medium">
              {chat.name[0].toUpperCase()}
            </div>
            <span className={cn(
              "absolute bottom-0 right-0 block w-3 h-3 rounded-full ring-2 ring-background",
              statusColors[chat.status]
            )} />
          </div>
          <div className="flex-1 min-w-0">
            <p className="font-medium truncate">{chat.name}</p>
            <p className="text-xs text-muted-foreground capitalize">{chat.status}</p>
          </div>
        </div>
      ))}
    </div>
  );
};