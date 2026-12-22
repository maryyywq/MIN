import { UserSearch } from '@/components/UserSearch';
import { Modal } from '@/components/ui/modal';
import { useUserSearch } from '@/hooks/useUserSearch';
import { useLanguage } from '@/i18n/LanguageContext';

interface NewChatDialogProps {
  onClose: () => void;
  onSelect: (username: string) => void;
  existingUsernames: string[];
}

export const NewChatDialog = ({ onClose, onSelect, existingUsernames }: NewChatDialogProps) => {
  const { t } = useLanguage();
  return (
    <Modal title={t('chat.newChat')} onClose={onClose}>
      <UserSearch
        search={useUserSearch()}
        onSelect={user => { onSelect(user.username); onClose(); }}
        autoFocus
        renderMark={user => existingUsernames.includes(user.username) && (
          <span className="text-xs text-muted-foreground">{t('chat.alreadyExists')}</span>
        )}
      />
    </Modal>
  );
};
