import { Avatar } from '@/components/ui/avatar';
import { isPending, type ChatMessage } from '@/hooks/useChatMessages';
import { useLanguage } from '@/i18n/LanguageContext';
import { cn } from '@/lib/utils';
import type { Reaction } from '@/types';
import { formatDateTime, formatTime } from '@/utils/dates';
import { previewOf } from '@/utils/preview';
import { Attachment } from './Attachment';

interface MessageBubbleProps {
  message: ChatMessage;
  /** The message this one answers. undefined if it is too old to be loaded. */
  parent?: ChatMessage;
  currentUserId: number;
  showSender: boolean;
  isHighlighted: boolean;
  onOpenMenu: (x: number, y: number) => void;
  onOpenParent: () => void;
  onReact: (emoji: string) => void;
  onDownload: () => void;
}

function groupReactions(reactions: Reaction[], currentUserId: number) {
  const groups = new Map<string, { count: number; isMine: boolean }>();
  for (const { emoji, user_id } of reactions) {
    const group = groups.get(emoji) ?? { count: 0, isMine: false };
    groups.set(emoji, { count: group.count + 1, isMine: group.isMine || user_id === currentUserId });
  }
  return [...groups];
}

export const MessageBubble = ({
  message, parent, currentUserId, showSender, isHighlighted, onOpenMenu, onOpenParent, onReact, onDownload,
}: MessageBubbleProps) => {
  const { t, locale } = useLanguage();
  const { content, isOwn } = message;
  const reactions = groupReactions(message.reactions, currentUserId);
  const tooltip = formatDateTime(message.sentAt, locale)
    + (message.editedAt ? `\n${t('chat.edited')}: ${formatDateTime(message.editedAt, locale)}` : '');

  return (
    <div id={`message-${message.id}`} className={cn('flex flex-col', isOwn ? 'items-end' : 'items-start')}>
      {showSender && !isOwn && (
        <div className="flex items-center gap-2 mb-1 ml-1">
          <Avatar src={message.senderAvatar} name={message.senderName} className="w-5 h-5 text-[10px]" />
          <span className="text-[11px] font-semibold text-primary/80">{message.senderName}</span>
        </div>
      )}
      <div
        title={tooltip}
        onContextMenu={e => {
          e.preventDefault();
          if (content.kind !== 'deleted' && !isPending(message)) onOpenMenu(e.clientX, e.clientY);
        }}
        className={cn(
          'max-w-[75%] rounded-lg px-4 py-2 shadow-sm transition-all duration-500',
          isOwn ? 'bg-primary text-primary-foreground' : 'bg-muted',
          isPending(message) && 'opacity-60',
          isHighlighted && 'ring-4 ring-offset-2 ring-primary scale-[1.02]',
        )}
      >
        {message.replyToId && (
          <button
            type="button"
            onClick={onOpenParent}
            className={cn(
              'block w-full text-left mb-2 p-2 rounded text-xs border-l-4 hover:opacity-80 transition-opacity',
              isOwn ? 'bg-white/10 border-white/40' : 'bg-black/5 border-primary/40',
            )}
          >
            <span className="block font-bold opacity-70">{t('chat.replyingTo')}</span>
            <span className="block truncate">{parent ? previewOf(parent.content, t) : '...'}</span>
          </button>
        )}

        {content.kind === 'file' && <Attachment file={content} onDownload={onDownload} />}
        {content.kind === 'text' && <p className="text-sm whitespace-pre-wrap break-words">{content.text}</p>}
        {(content.kind === 'deleted' || content.kind === 'undecryptable') && (
          <p className="text-sm italic opacity-70">{previewOf(content, t)}</p>
        )}

        <p className="text-[10px] opacity-70 text-right mt-1">
          {message.editedAt && `${t('chat.edited')} `}{formatTime(message.sentAt, locale)}
        </p>

        {reactions.length > 0 && (
          <div className={cn('flex flex-wrap gap-1 mt-1', isOwn && 'justify-end')}>
            {reactions.map(([emoji, { count, isMine }]) => (
              <button
                key={emoji}
                type="button"
                onClick={() => onReact(emoji)}
                className={cn(
                  'text-[11px] px-1.5 py-0.5 rounded-full border transition-transform hover:scale-105',
                  isMine ? 'border-current bg-white/20' : 'border-transparent bg-black/10',
                )}
              >
                {emoji} <span className="opacity-80 font-semibold">{count}</span>
              </button>
            ))}
          </div>
        )}
      </div>
    </div>
  );
};
