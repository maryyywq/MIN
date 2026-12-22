import { Camera, LogOut, ShieldCheck, UserMinus } from 'lucide-react';
import { useCallback, useEffect, useState } from 'react';
import toast from 'react-hot-toast';
import { UserSearch } from '@/components/UserSearch';
import { Avatar } from '@/components/ui/avatar';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Modal } from '@/components/ui/modal';
import { useAuth } from '@/contexts/AuthContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useSocket } from '@/contexts/SocketContext';
import { useUserSearch } from '@/hooks/useUserSearch';
import type { TranslationKey } from '@/i18n';
import { useLanguage } from '@/i18n/LanguageContext';
import { avatarProblem, getServerUrl, readAsDataUrl } from '@/lib/utils';
import type { GroupMember } from '@/types';
import { encodeArg, parseJson } from '@/utils/protocol';

interface GroupSettingsDialogProps {
  groupId: number;
  groupName: string;
  groupAvatar?: string;
  onClose: () => void;
  onChanged: () => void;
  onLeft: () => void;
}

export const GroupSettingsDialog = ({ groupId, groupName, groupAvatar, onClose, onChanged, onLeft }: GroupSettingsDialogProps) => {
  const [name, setName] = useState(groupName);
  const [newAvatar, setNewAvatar] = useState<string>();
  const [members, setMembers] = useState<GroupMember[]>([]);
  const search = useUserSearch();
  const { send, on, request } = useSocket();
  const { addMember } = useGroupE2EE();
  const { user } = useAuth();
  const { t } = useLanguage();
  const isAdmin = members.some(m => m.id === user?.id && m.role === 'admin');

  const loadMembers = useCallback(() => { send(`GET_GROUP_MEMBERS ${groupId}`); }, [send, groupId]);

  useEffect(() => {
    const off = on('GROUP_MEMBERS', payload => {
      const reply = parseJson<{ group_id: number; members: GroupMember[] }>(payload);
      if (reply?.group_id === groupId) setMembers(reply.members);
    });
    loadMembers();
    return off;
  }, [on, groupId, loadMembers]);

  const attempt = async (action: () => Promise<unknown>, success: TranslationKey, failure: TranslationKey) => {
    try {
      await action();
      toast.success(t(success));
      onChanged();
      return true;
    } catch {
      toast.error(t(failure));
      return false;
    }
  };

  const handleSave = async () => {
    const avatar = newAvatar ? ` AVATAR "${newAvatar}"` : '';
    const command = `UPDATE_GROUP ${groupId} NAME "${encodeArg(name.trim())}"${avatar}`;
    if (await attempt(() => request(command, 'OK', 'ERROR'), 'profile.updateSuccess', 'profile.updateError')) onClose();
  };

  const handleAdd = async (username: string) => {
    if (await attempt(() => addMember(groupId, username), 'chat.memberAdded', 'errors.errorAddingMember')) {
      search.setQuery('');
      loadMembers();
    }
  };

  const handleRemove = async (username: string) => {
    const command = `REMOVE_GROUP_MEMBER ${groupId} ${username}`;
    await attempt(() => request(command, 'OK', 'ERROR'), 'chat.memberRemoved', 'errors.tryAgainLater');
    loadMembers();
  };

  const handleLeave = async () => {
    try {
      await request(`LEAVE_GROUP ${groupId}`, 'OK', 'ERROR');
      onLeft();
    } catch {
      toast.error(t('errors.tryAgainLater'));
    }
  };

  const handleAvatar = async (file: File | undefined) => {
    if (!file) return;
    const problem = avatarProblem(file);
    if (problem) toast.error(t(problem));
    else setNewAvatar(await readAsDataUrl(file));
  };

  return (
    <Modal title={t('chat.editGroup')} onClose={onClose}>
      <div className="relative w-24 h-24 mx-auto">
        <Avatar src={newAvatar ?? groupAvatar} name={name} className="w-24 h-24 text-3xl font-bold" />
        {isAdmin && (
          <label className="absolute inset-0 rounded-full flex items-center justify-center bg-black/40 opacity-0 hover:opacity-100 focus-within:opacity-100 cursor-pointer transition-opacity">
            <Camera className="text-white" />
            <input type="file" className="sr-only" accept="image/*" onChange={e => handleAvatar(e.target.files?.[0])} />
          </label>
        )}
      </div>

      <label className="block text-sm font-medium space-y-2">
        <span>{t('chat.groupName')}</span>
        <span className="flex gap-2">
          <Input value={name} onChange={e => setName(e.target.value)} maxLength={100} disabled={!isAdmin} />
          {isAdmin && <Button onClick={handleSave} disabled={!name.trim()}>{t('chat.save')}</Button>}
        </span>
      </label>

      <div className="border-t pt-4 space-y-2">
        <p className="text-sm font-medium">{t('chat.members')}</p>
        {isAdmin && (
          <UserSearch
            search={search}
            placeholder={t('chat.addMember')}
            onSelect={u => { if (!members.some(m => m.id === u.id)) handleAdd(u.username); }}
            renderMark={u => members.some(m => m.id === u.id) && (
              <span className="text-xs text-muted-foreground">{t('chat.inGroup')}</span>
            )}
          />
        )}
        <ul className="max-h-40 overflow-y-auto space-y-1">
          {members.map(m => (
            <li key={m.id} className="flex items-center gap-2 p-2 bg-muted/50 rounded-md text-sm">
              <Avatar src={getServerUrl(m.avatar_url)} name={m.username} className="w-6 h-6 text-[10px]" />
              <span className="font-medium truncate">{m.display_name || m.username}</span>
              {m.id === user?.id && <span className="text-xs text-muted-foreground">({t('chat.you')})</span>}
              {m.role === 'admin' && <ShieldCheck className="h-3 w-3 text-primary shrink-0" />}
              {isAdmin && m.role !== 'admin' && (
                <Button variant="ghost" size="icon" className="h-6 w-6 ml-auto text-destructive" onClick={() => handleRemove(m.username)} aria-label={t('chat.delete')}>
                  <UserMinus className="h-4 w-4" />
                </Button>
              )}
            </li>
          ))}
        </ul>
      </div>

      <Button variant="destructive" className="w-full" onClick={handleLeave}>
        <LogOut className="h-4 w-4 mr-2" />{t('chat.leaveGroup')}
      </Button>
    </Modal>
  );
};
