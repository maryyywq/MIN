import { Check, Loader2, Plus, X } from 'lucide-react';
import { useState } from 'react';
import toast from 'react-hot-toast';
import { UserSearch } from '@/components/UserSearch';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Modal } from '@/components/ui/modal';
import { useAuth } from '@/contexts/AuthContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useSocket } from '@/contexts/SocketContext';
import { useUserSearch } from '@/hooks/useUserSearch';
import { useLanguage } from '@/i18n/LanguageContext';
import type { UserSummary } from '@/types';
import { encodeArg } from '@/utils/protocol';

interface CreateGroupDialogProps {
  onClose: () => void;
  onCreated: (groupId: number) => void;
}

export const CreateGroupDialog = ({ onClose, onCreated }: CreateGroupDialogProps) => {
  const [name, setName] = useState('');
  const [members, setMembers] = useState<UserSummary[]>([]);
  const [isCreating, setIsCreating] = useState(false);
  const search = useUserSearch();
  const { request } = useSocket();
  const { setUpGroup } = useGroupE2EE();
  const { user } = useAuth();
  const { t } = useLanguage();

  const isMember = (id: number) => members.some(m => m.id === id);
  const toggle = (u: UserSummary) => setMembers(isMember(u.id) ? members.filter(m => m.id !== u.id) : [...members, u]);

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!members.length) {
      toast.error(t('errors.noMembers'));
      return;
    }
    setIsCreating(true);
    try {
      const groupId = Number(await request(`CREATE_GROUP ${encodeArg(name.trim())}`, 'GROUP_CREATED', 'ERROR'));
      onCreated(groupId);
      await setUpGroup(groupId, [user!.username, ...members.map(m => m.username)]);
      toast.success(t('chat.groupCreated'));
      onClose();
    } catch {
      toast.error(t('errors.errorAddingMember'));
      setIsCreating(false);
    }
  };

  return (
    <Modal title={t('chat.createGroup')} onClose={onClose}>
      <form onSubmit={handleSubmit} className="space-y-4">
        <label className="block text-sm font-medium space-y-1">
          <span>{t('chat.groupName')}</span>
          <Input value={name} onChange={e => setName(e.target.value)} maxLength={100} autoFocus />
        </label>
        <div className="space-y-1">
          <p className="text-sm font-medium">{t('chat.members')}</p>
          <UserSearch
            search={search}
            onSelect={toggle}
            renderMark={u => isMember(u.id) && <Check className="h-4 w-4 text-primary" />}
          />
        </div>
        {members.length > 0 && (
          <div className="flex flex-wrap gap-1 bg-muted/30 p-2 rounded-md border border-border/50">
            {members.map(m => (
              <button key={m.id} type="button" onClick={() => toggle(m)} className="bg-primary/10 text-primary px-2 py-1 rounded-full text-xs font-medium flex items-center gap-1 hover:text-destructive transition-colors">
                {m.display_name || m.username}<X className="h-3 w-3" />
              </button>
            ))}
          </div>
        )}
        <Button type="submit" className="w-full" disabled={isCreating || !name.trim() || !members.length}>
          {isCreating
            ? <><Loader2 className="h-4 w-4 mr-2 animate-spin" />{t('common.saving')}</>
            : <><Plus className="h-4 w-4 mr-2" />{t('chat.createGroup')}</>}
        </Button>
      </form>
    </Modal>
  );
};
