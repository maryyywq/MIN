import React, { useState, useEffect, useRef } from 'react';
import { Input } from '@/components/ui/input';
import { Button } from '@/components/ui/button';
import { Send, X, Paperclip, Loader2 } from 'lucide-react';
import { useLanguage } from '@/i18n/LanguageContext';
import toast from 'react-hot-toast';
import type { Message } from '@/types';
import { fileEncryption } from '@/services/fileEncryption';

interface MessageInputProps {
  onSend: (text: string) => void;
  disabled?: boolean;
  editMsg?: Message | null;
  replyMsg?: Message | null;
  onCancelEdit?: () => void;
  onReplyClick?: () => void;
}

const MAX_FILE_SIZE = 20 * 1024 * 1024; // 20 MB Лимит (сервер настроен на 25 MB)

export const MessageInput: React.FC<MessageInputProps> = ({ onSend, disabled, editMsg, replyMsg, onCancelEdit, onReplyClick }) => {
  const [text, setText] = useState('');
  const [isEncrypting, setIsEncrypting] = useState(false);
  const { t } = useLanguage();
  const inputRef = useRef<HTMLInputElement>(null);
  const fileInputRef = useRef<HTMLInputElement>(null);

  useEffect(() => {
    if (editMsg) {
      if (editMsg.content.startsWith('[E2E_FILE:')) {
        toast.error("Нельзя редактировать файлы");
        if (onCancelEdit) onCancelEdit();
        return;
      }
      setText(editMsg.content);
      inputRef.current?.focus();
    }
  }, [editMsg, onCancelEdit]);

  const handleSubmit = (e: React.FormEvent) => {
    e.preventDefault();
    if (text.trim()) {
      onSend(text);
      setText('');
      if ((editMsg || replyMsg) && onCancelEdit) onCancelEdit();
    }
  };

  const handleFileChange = async (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;

    if (file.size > MAX_FILE_SIZE) {
      toast.error(t('chat.fileTooLarge') || 'Файл слишком большой. Максимум 20 МБ');
      return;
    }

    setIsEncrypting(true);
    try {
      const { encryptedBase64, keyBase64, nonceBase64 } = await fileEncryption.encryptFile(file);
      const payload = `[E2E_FILE:${file.name}:${file.type}:${file.size}:${nonceBase64}:${keyBase64}]${encryptedBase64}`;
      onSend(payload);
      if ((editMsg || replyMsg) && onCancelEdit) onCancelEdit();
    } catch (err) {
      toast.error("Ошибка шифрования файла");
    } finally {
      setIsEncrypting(false);
      if (fileInputRef.current) fileInputRef.current.value = '';
    }
  };

  return (
    <div className="border-t p-4 flex flex-col gap-2 bg-background relative">
      {isEncrypting && (
        <div className="absolute inset-0 z-10 bg-background/80 flex items-center justify-center backdrop-blur-sm">
          <Loader2 className="h-6 w-6 animate-spin text-primary mr-2" />
          <span className="text-sm font-medium">Шифрование файла...</span>
        </div>
      )}

      {(editMsg || replyMsg) && (
        <div className="bg-muted p-2 rounded-md flex justify-between items-center border-l-4 border-primary cursor-pointer hover:bg-muted/80 transition-colors" onClick={onReplyClick}>
          <div className="text-xs truncate mr-2 flex-1">
            <p className="font-bold">{editMsg ? t('chat.edit') : t('chat.replyingTo')}</p>
            <p className="opacity-70 truncate">
              {(editMsg || replyMsg)?.content.startsWith('[E2E_FILE:') ? `🔒 ${t('chat.attachment')}` : (editMsg || replyMsg)?.content}
            </p>
          </div>
          <Button variant="ghost" size="icon" className="h-6 w-6 shrink-0" onClick={(e) => { e.stopPropagation(); if (onCancelEdit) onCancelEdit(); }}>
            <X className="h-4 w-4" />
          </Button>
        </div>
      )}

      <form onSubmit={handleSubmit} className="flex gap-2 items-center">
        {!editMsg && (
          <>
            <input type="file" className="hidden" ref={fileInputRef} onChange={handleFileChange} disabled={isEncrypting || disabled} />
            <Button type="button" variant="ghost" size="icon" disabled={disabled || isEncrypting} onClick={() => fileInputRef.current?.click()}>
              <Paperclip className="h-5 w-5 text-muted-foreground" />
            </Button>
          </>
        )}

        <Input
          ref={inputRef}
          value={text}
          onChange={(e) => setText(e.target.value)}
          placeholder={t('chat.typeMessage')}
          disabled={disabled || isEncrypting}
          className="flex-1"
        />
        <Button type="submit" size="icon" disabled={disabled || isEncrypting || !text.trim()}>
          <Send className="h-4 w-4" />
        </Button>
      </form>
    </div>
  );
};