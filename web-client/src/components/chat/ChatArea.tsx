import { useCallback, useEffect, useRef, useState } from 'react';
import toast from 'react-hot-toast';
import { GroupSettingsDialog } from '@/components/dialogs/GroupSettingsDialog';
import { KeyChangedError, useE2EE } from '@/contexts/E2EEContext';
import { useChatMessages, type ChatMessage } from '@/hooks/useChatMessages';
import { useLanguage } from '@/i18n/LanguageContext';
import type { MessageContent } from '@/services/messageFormat';
import type { Chat } from '@/types';
import { GroupChatHeader, PrivateChatHeader } from './ChatHeader';
import { downloadFile } from './files';
import { MessageBubble } from './MessageBubble';
import { MessageInput, type ComposeTarget } from './MessageInput';
import { MessageMenu } from './MessageMenu';

const HIGHLIGHT_MS = 2000;

interface ChatAreaProps {
  chat: Chat;
  currentUserId: number;
  onChatChanged: () => void;
  onLeft: () => void;
}

/** One open chat. Give it a new key when the chat changes. */
export const ChatArea = ({ chat, currentUserId, onChatChanged, onLeft }: ChatAreaProps) => {
  const { t } = useLanguage();
  const { identity } = useE2EE();
  const [target, setTarget] = useState<ComposeTarget | null>(null);
  const [menu, setMenu] = useState<{ x: number; y: number; message: ChatMessage } | null>(null);
  const [isSettingsOpen, setIsSettingsOpen] = useState(false);
  const [highlightedId, setHighlightedId] = useState<number | null>(null);
  const endRef = useRef<HTMLDivElement>(null);

  const handleSendFailed = useCallback(() => { toast.error(t('errors.messageNotSent')); }, [t]);
  const { messages, sendMessage, editMessage, deleteMessage, toggleReaction } = useChatMessages(chat.ref, handleSendFailed);

  // Only a new message scrolls the chat, not an edit or a reaction.
  const messageCount = messages.length;
  useEffect(() => { endRef.current?.scrollIntoView({ behavior: 'smooth' }); }, [messageCount]);

  const closeMenu = useCallback(() => setMenu(null), []);

  const handleSubmit = async (content: MessageContent): Promise<boolean> => {
    try {
      if (target?.action === 'edit' && content.kind === 'text') await editMessage(target.message.id, content.text);
      else await sendMessage(content, target?.message.id ?? null);
      setTarget(null);
      return true;
    } catch (error) {
      toast.error(t(error instanceof KeyChangedError ? 'security.keyChanged' : 'errors.messageNotSent'));
      return false;
    }
  };

  const openMessage = (id: number) => {
    const element = document.getElementById(`message-${id}`);
    if (!element) {
      toast.error(t('chat.messageNotFound'));
      return;
    }
    element.scrollIntoView({ behavior: 'smooth', block: 'center' });
    setHighlightedId(id);
    setTimeout(() => setHighlightedId(null), HIGHLIGHT_MS);
  };

  const download = ({ content }: ChatMessage) => {
    if (content.kind !== 'file') return;
    try {
      downloadFile(content);
      toast.success(t('chat.fileDownloaded'));
    } catch {
      toast.error(t('errors.fileDecryptionFailed'));
    }
  };

  return (
    <div className="flex flex-col h-full bg-background">
      {chat.ref.type === 'group'
        ? <GroupChatHeader chat={chat} onOpenSettings={() => setIsSettingsOpen(true)} />
        : <PrivateChatHeader chat={chat} username={chat.ref.username} />}

      <div className="flex-1 overflow-y-auto p-4 space-y-4">
        {messages.map(message => (
          <MessageBubble
            key={message.id}
            message={message}
            parent={messages.find(m => m.id === message.replyToId)}
            currentUserId={currentUserId}
            showSender={chat.ref.type === 'group'}
            isHighlighted={highlightedId === message.id}
            onOpenMenu={(x, y) => setMenu({ x, y, message })}
            onOpenParent={() => message.replyToId && openMessage(message.replyToId)}
            onReact={emoji => toggleReaction(message.id, emoji)}
            onDownload={() => download(message)}
          />
        ))}
        <div ref={endRef} />
      </div>

      <MessageInput
        key={target?.action === 'edit' ? target.message.id : 'new'}
        target={target}
        disabled={!identity}
        onSubmit={handleSubmit}
        onCancelTarget={() => setTarget(null)}
        onOpenTarget={() => target && openMessage(target.message.id)}
      />

      {menu && (
        <MessageMenu
          {...menu}
          onClose={closeMenu}
          onReact={emoji => toggleReaction(menu.message.id, emoji)}
          onReply={() => setTarget({ action: 'reply', message: menu.message })}
          onEdit={() => setTarget({ action: 'edit', message: menu.message })}
          onDelete={() => deleteMessage(menu.message.id)}
          onDownload={() => download(menu.message)}
        />
      )}
      {isSettingsOpen && chat.ref.type === 'group' && (
        <GroupSettingsDialog
          groupId={chat.ref.id}
          groupName={chat.name}
          groupAvatar={chat.avatar}
          onClose={() => setIsSettingsOpen(false)}
          onChanged={onChatChanged}
          onLeft={onLeft}
        />
      )}
    </div>
  );
};
