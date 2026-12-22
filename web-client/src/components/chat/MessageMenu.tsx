import { Download } from 'lucide-react';
import { useEffect } from 'react';
import type { ChatMessage } from '@/hooks/useChatMessages';
import { useLanguage } from '@/i18n/LanguageContext';

const QUICK_EMOJIS = ['👍', '❤️', '😂', '😮', '😢', '🔥', '💩', '🖕'];
const MENU_WIDTH = 330;
const MENU_HEIGHT = 200;

interface MessageMenuProps {
  message: ChatMessage;
  x: number;
  y: number;
  onClose: () => void;
  onReact: (emoji: string) => void;
  onReply: () => void;
  onEdit: () => void;
  onDelete: () => void;
  onDownload: () => void;
}

export const MessageMenu = ({
  message, x, y, onClose, onReact, onReply, onEdit, onDelete, onDownload,
}: MessageMenuProps) => {
  const { t } = useLanguage();
  const { content, isOwn } = message;
  const itemClass = 'w-full px-4 py-2 text-left hover:bg-accent flex items-center gap-2';

  // A click on an item also reaches the document, so every action closes the menu.
  useEffect(() => {
    document.addEventListener('click', onClose);
    return () => document.removeEventListener('click', onClose);
  }, [onClose]);

  return (
    <div
      className="fixed z-50 bg-popover border rounded shadow-md text-sm"
      style={{
        left: Math.max(0, Math.min(x, window.innerWidth - MENU_WIDTH)),
        top: Math.max(0, Math.min(y, window.innerHeight - MENU_HEIGHT)),
      }}
    >
      <div className="flex gap-2 p-2 border-b bg-muted/30">
        {QUICK_EMOJIS.map(emoji => (
          <button key={emoji} type="button" onClick={() => onReact(emoji)} className="hover:scale-125 transition-transform text-lg">{emoji}</button>
        ))}
      </div>
      {content.kind === 'file' && (
        <button type="button" className={itemClass} onClick={onDownload}>
          <Download className="h-4 w-4" />{t(content.mime.startsWith('image/') ? 'chat.saveImage' : 'chat.downloadFile')}
        </button>
      )}
      <button type="button" className={itemClass} onClick={onReply}>{t('chat.reply')}</button>
      {isOwn && content.kind === 'text' && <button type="button" className={itemClass} onClick={onEdit}>{t('chat.edit')}</button>}
      {isOwn && <button type="button" className={`${itemClass} text-destructive`} onClick={onDelete}>{t('chat.delete')}</button>}
    </div>
  );
};
