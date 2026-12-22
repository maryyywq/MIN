import { Avatar } from '@/components/ui/avatar';
import { useLanguage } from '@/i18n/LanguageContext';
import { cn } from '@/lib/utils';
import { chatKey, type Chat, type ChatRef } from '@/types';
import { formatChatTime } from '@/utils/dates';

interface ChatListProps {
  chats: Chat[];
  selected: ChatRef | null;
  onSelect: (chat: ChatRef) => void;
}

export const ChatList = ({ chats, selected, onSelect }: ChatListProps) => {
  const { t, locale } = useLanguage();
  const selectedKey = selected && chatKey(selected);

  return (
    <nav className="h-full overflow-y-auto p-2">
      {chats.map(chat => {
        const key = chatKey(chat.ref);
        return (
          <button
            key={key}
            type="button"
            className={cn(
              'w-full flex items-start gap-3 px-4 py-3 text-left rounded-lg transition-colors',
              key === selectedKey ? 'bg-accent text-accent-foreground' : 'hover:bg-muted',
            )}
            onClick={() => onSelect(chat.ref)}
          >
            <span className="relative">
              <Avatar src={chat.avatar} name={chat.name} className="w-10 h-10 text-sm" />
              {chat.isOnline && <span className="absolute bottom-0 right-0 w-3 h-3 rounded-full bg-green-500 border-2 border-card" />}
            </span>
            <span className="flex-1 min-w-0">
              <span className="flex justify-between items-baseline">
                <span className="font-medium truncate">{chat.name}</span>
                {chat.lastMessage && (
                  <span className="text-xs text-muted-foreground ml-2 shrink-0">
                    {formatChatTime(chat.lastMessage.sentAt, locale, t)}
                  </span>
                )}
              </span>
              {chat.lastMessage && (
                <span className="block text-sm text-muted-foreground truncate mt-0.5">{chat.lastMessage.preview}</span>
              )}
            </span>
          </button>
        );
      })}
    </nav>
  );
};
