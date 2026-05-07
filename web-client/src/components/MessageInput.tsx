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
  onCancelEdit?: () => void;
}

export const MessageInput: React.FC<MessageInputProps> = ({ onSend, disabled, editMsg, onCancelEdit }) => {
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
      if (editMsg && onCancelEdit) onCancelEdit();
    }
  };

  return (
    <form onSubmit={handleSubmit} className="border-t p-4 flex gap-2 items-center">
      {editMsg && (
        <Button variant="ghost" size="icon" onClick={onCancelEdit} type="button">
          <X className="h-4 w-4" />
        </Button>
      )}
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
  );
};