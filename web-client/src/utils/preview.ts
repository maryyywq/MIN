import type { Translate } from '@/i18n/LanguageContext';
import type { MessageContent } from '@/services/messageFormat';

export type DisplayContent = MessageContent | { kind: 'deleted' } | { kind: 'undecryptable' };

/** One line that describes a message in the chat list and in quotes. */
export function previewOf(content: DisplayContent, t: Translate): string {
  switch (content.kind) {
    case 'text': return content.text;
    case 'file': return `📎 ${content.name}`;
    case 'deleted': return t('chat.deletedMessage');
    case 'undecryptable': return `🔒 ${t('chat.encryptedMessage')}`;
  }
}
