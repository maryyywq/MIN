import { Loader2, Paperclip, Send, X } from 'lucide-react';
import { useRef, useState } from 'react';
import toast from 'react-hot-toast';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import type { ChatMessage } from '@/hooks/useChatMessages';
import { useLanguage } from '@/i18n/LanguageContext';
import type { MessageContent } from '@/services/messageFormat';
import { previewOf } from '@/utils/preview';
import { MAX_FILE_SIZE, encryptToContent } from './files';

/** The message that the text being typed edits or answers. */
export interface ComposeTarget {
  action: 'edit' | 'reply';
  message: ChatMessage;
}

interface MessageInputProps {
  target: ComposeTarget | null;
  disabled: boolean;
  /** Resolves to false if the message was not sent, so that the text is kept. */
  onSubmit: (content: MessageContent) => Promise<boolean>;
  onCancelTarget: () => void;
  onOpenTarget: () => void;
}

/** Give it a new key when editing starts: the initial text is taken from the edited message. */
export const MessageInput = ({ target, disabled, onSubmit, onCancelTarget, onOpenTarget }: MessageInputProps) => {
  const isEditing = target?.action === 'edit';
  const [text, setText] = useState(
    () => isEditing && target.message.content.kind === 'text' ? target.message.content.text : '');
  const [isEncrypting, setIsEncrypting] = useState(false);
  const fileInputRef = useRef<HTMLInputElement>(null);
  const { t } = useLanguage();

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    const sentText = text;
    if (!sentText.trim()) return;
    setText('');
    if (!await onSubmit({ kind: 'text', text: sentText })) setText(sentText);
  };

  const handleFile = async (file: File | undefined) => {
    if (!file) return;
    if (file.size > MAX_FILE_SIZE) {
      toast.error(t('chat.fileTooLarge'));
      return;
    }
    setIsEncrypting(true);
    try {
      await onSubmit(await encryptToContent(file));
    } catch {
      toast.error(t('errors.encryptionFailed'));
    } finally {
      setIsEncrypting(false);
    }
  };

  return (
    <div className="border-t p-4 flex flex-col gap-2 bg-background relative">
      {isEncrypting && (
        <div className="absolute inset-0 z-10 bg-background/80 flex items-center justify-center backdrop-blur-sm">
          <Loader2 className="h-6 w-6 animate-spin text-primary mr-2" />
          <span className="text-sm font-medium">{t('chat.encryptingFile')}</span>
        </div>
      )}

      {target && (
        <div className="bg-muted rounded-md flex items-center border-l-4 border-primary">
          <button type="button" className="text-xs p-2 flex-1 min-w-0 text-left hover:opacity-80" onClick={onOpenTarget}>
            <span className="block font-bold">{t(isEditing ? 'chat.edit' : 'chat.replyingTo')}</span>
            <span className="block opacity-70 truncate">{previewOf(target.message.content, t)}</span>
          </button>
          <Button variant="ghost" size="icon" className="h-6 w-6 mr-2 shrink-0" onClick={onCancelTarget} aria-label={t('common.cancel')}>
            <X className="h-4 w-4" />
          </Button>
        </div>
      )}

      <form onSubmit={handleSubmit} className="flex gap-2 items-center">
        {!isEditing && (
          <>
            <input
              type="file"
              className="hidden"
              ref={fileInputRef}
              onChange={e => {
                handleFile(e.target.files?.[0]);
                e.target.value = ''; // so that the same file can be chosen again
              }}
            />
            <Button type="button" variant="ghost" size="icon" disabled={disabled} onClick={() => fileInputRef.current?.click()} aria-label={t('chat.attachFile')}>
              <Paperclip className="h-5 w-5 text-muted-foreground" />
            </Button>
          </>
        )}
        <Input value={text} onChange={e => setText(e.target.value)} placeholder={t('chat.typeMessage')} disabled={disabled} className="flex-1" autoFocus />
        <Button type="submit" size="icon" disabled={disabled || !text.trim()} aria-label={t('chat.send')}><Send className="h-4 w-4" /></Button>
      </form>
    </div>
  );
};
