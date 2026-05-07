import React, { useState, useEffect, useRef } from 'react';
import { Input } from '@/components/ui/input';
import { Button } from '@/components/ui/button';
import { Send, X } from 'lucide-react';
import { useLanguage } from '@/i18n/LanguageContext';
import type { Message } from '@/types';

interface MessageInputProps {
  onSend: (text: string) => void;
  disabled?: boolean;
  editMsg?: Message | null;
  replyMsg?: Message | null;
  onCancelEdit?: () => void;
  onReplyClick?: () => void; // <--- Добавили пропс для клика по превью
}

export const MessageInput: React.FC<MessageInputProps> = ({ onSend, disabled, editMsg, replyMsg, onCancelEdit, onReplyClick }) => {
  const [text, setText] = useState('');
  const { t } = useLanguage();
  const inputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (editMsg) {
      setText(editMsg.content);
      inputRef.current?.focus();
    }
  }, [editMsg]);

  const handleSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (text.trim()) {
      onSend(text);
      setText('');
      if ((editMsg || replyMsg) && onCancelEdit) onCancelEdit();
    }
  };

  return (
    <div className="border-t p-4 flex flex-col gap-2">
      {/* ПРЕВЬЮ ОТВЕТА ИЛИ РЕДАКТИРОВАНИЯ */}
      {(editMsg || replyMsg) && (
        <div 
          className="bg-muted p-2 rounded-md flex justify-between items-center border-l-4 border-primary cursor-pointer hover:bg-muted/80 transition-colors"
          onClick={onReplyClick} // <--- Добавили обработчик клика
        >
          <div className="text-xs truncate mr-2 flex-1">
            <p className="font-bold">{editMsg ? t('chat.edit') : t('chat.replyingTo')}</p>
            <p className="opacity-70 truncate">{(editMsg || replyMsg)?.content}</p>
          </div>
          <Button 
            variant="ghost" 
            size="icon" 
            className="h-6 w-6 shrink-0" 
            onClick={(e) => { 
              e.stopPropagation(); // <--- Чтобы при клике на крестик не происходил скролл к сообщению
              if (onCancelEdit) onCancelEdit(); 
            }}
          >
            <X className="h-4 w-4" />
          </Button>
        </div>
      )}

      <form onSubmit={handleSubmit} className="flex gap-2 items-center">
        <Input
          ref={inputRef}
          value={text}
          onChange={(e) => setText(e.target.value)}
          placeholder={t('chat.typeMessage')}
          disabled={disabled}
          className="flex-1"
        />
        <Button type="submit" size="icon" disabled={disabled || !text.trim()}>
          <Send className="h-4 w-4" />
        </Button>
      </form>
    </div>
  );
};