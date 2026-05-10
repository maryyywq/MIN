import React, { useState, useEffect, useCallback, useMemo } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useAuth } from '@/contexts/AuthContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card } from '@/components/ui/card';
import { motion } from 'framer-motion';
import { X, Camera, Search, UserMinus, LogOut, ShieldCheck, RefreshCw } from 'lucide-react';
import toast from 'react-hot-toast';
import { getServerUrl, debounce } from '@/lib/utils';
import sodium from 'libsodium-wrappers';

interface GroupSettingsProps {
  isOpen: boolean;
  onClose: () => void;
  groupId: number;
  groupName: string;
  groupAvatar?: string;
}

export const GroupSettingsDialog: React.FC<GroupSettingsProps> = ({ isOpen, onClose, groupId, groupName, groupAvatar }) => {
  const [name, setName] = useState(groupName);
  const [avatar, setAvatar] = useState<string | null>(groupAvatar || null);
  const [members, setMembers] = useState<any[]>([]);
  const [searchQuery, setSearchQuery] = useState('');
  const [searchResults, setSearchResults] = useState<any[]>([]);
  
  const { send, on, off } = useSocket();
  const { t } = useLanguage();
  const { getPublicKeyForUser } = useE2EE();
  const { getGroupKey, createAndDistributeGroupKey } = useGroupE2EE();
  const { user } = useAuth();

  const isAdmin = useMemo(() => {
    const me = members.find(m => m.id === user?.id);
    return me?.role === 'admin';
  }, [members, user]);

  useEffect(() => {
    if (isOpen) {
      setName(groupName);
      setAvatar(groupAvatar || null);
      send(`GET_GROUP_MEMBERS ${groupId}`);
    }
  }, [isOpen, groupName, groupAvatar, groupId, send]);

  useEffect(() => {
    if (!isOpen) return;

    const handleMembers = (payload: string) => {
      try { setMembers(JSON.parse(payload)); } catch (e) {}
    };
    const handleSearch = (payload: string) => {
      try { setSearchResults(JSON.parse(payload)); } catch (e) {}
    };

    on('GROUP_MEMBERS', handleMembers);
    on('SEARCH_RESULT', handleSearch);

    return () => {
      off('GROUP_MEMBERS', handleMembers);
      off('SEARCH_RESULT', handleSearch);
    };
  }, [isOpen, on, off]);

  const searchUsers = useCallback(
    debounce((q: string) => {
      if (q.length < 2) setSearchResults([]);
      else send(`SEARCH_USERS ${q}`);
    }, 300),
    [send]
  );

  useEffect(() => { searchUsers(searchQuery); }, [searchQuery, searchUsers]);

  const handleSave = () => {
    if (!name.trim()) return;
    const isNewAvatar = avatar && avatar.startsWith('data:image');
    send(`UPDATE_GROUP ${groupId} NAME "${name}" ${isNewAvatar ? `AVATAR "${avatar}"` : ""}`);
    toast.success(t('profile.updateSuccess'));
    send('GET_CHATS');
    onClose();
  };

  const handleAddMember = async (targetUsername: string) => {
    try {
      const pubKeyBase64 = await getPublicKeyForUser(targetUsername);
      if (!pubKeyBase64) { 
        toast.error(t('errors.noEncryptionKeys')); 
        return; 
      }
      
      const groupKey = await getGroupKey(groupId);
      if (!groupKey) { 
        toast.error(t('errors.groupKeyError')); 
        return; 
      }

      await sodium.ready;
      const keyBytes = sodium.from_base64(groupKey);
      const pubKeyBytes = sodium.from_base64(pubKeyBase64);
      const encrypted = sodium.crypto_box_seal(keyBytes, pubKeyBytes);
      const encKeyBase64 = sodium.to_base64(encrypted);

      send(`ADD_GROUP_MEMBER ${groupId} ${targetUsername} ${encKeyBase64}`);
      toast.success(t('chat.memberAdded'));
      
      setSearchQuery('');
      setTimeout(() => send(`GET_GROUP_MEMBERS ${groupId}`), 500);
    } catch (e) { 
      toast.error(t('errors.errorAddingMember')); 
    }
  };

  const handleRemoveMember = async (targetUsername: string) => {
    send(`REMOVE_GROUP_MEMBER ${groupId} ${targetUsername}`);
    toast.success(t('chat.memberRemoved'));
    setTimeout(() => send(`GET_GROUP_MEMBERS ${groupId}`), 500);
  };

  const handleLeaveGroup = () => {
    send(`LEAVE_GROUP ${groupId}`);
    send('GET_CHATS');
    onClose();
  };

  const handleFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onloadend = () => setAvatar(reader.result as string);
    reader.readAsDataURL(file);
  };

  if (!isOpen) return null;

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50 p-4">
      <motion.div initial={{ opacity: 0, scale: 0.95 }} animate={{ opacity: 1, scale: 1 }} className="w-full max-w-md max-h-[90vh] overflow-y-auto">
        <Card className="p-6 space-y-4">
          <div className="flex justify-between items-center border-b pb-2">
            <h3 className="text-lg font-bold">{t('chat.editGroup')}</h3>
            <Button variant="ghost" size="icon" onClick={onClose}><X /></Button>
          </div>

          <div className="flex flex-col items-center gap-3">
            <div className="relative w-24 h-24 rounded-full bg-primary/10 overflow-hidden border-2 border-primary/20">
              {avatar ? (
                <img src={getServerUrl(avatar)} className="w-full h-full object-cover" />
              ) : (
                <div className="w-full h-full flex items-center justify-center text-3xl font-bold text-primary">{name[0]}</div>
              )}
              {isAdmin && (
                <label className="absolute inset-0 flex items-center justify-center bg-black/40 opacity-0 hover:opacity-100 cursor-pointer transition-opacity">
                  <Camera className="text-white" />
                  <input type="file" className="hidden" accept="image/*" onChange={handleFileChange} />
                </label>
              )}
            </div>
          </div>

          <div className="space-y-2">
            <label className="text-sm font-medium">{t('chat.groupName')}</label>
            <div className="flex gap-2">
              <Input value={name} onChange={(e) => setName(e.target.value)} disabled={!isAdmin} />
              {isAdmin && <Button onClick={handleSave}>{t('chat.save')}</Button>}
            </div>
          </div>

          <div className="border-t pt-4 space-y-2">
            <label className="text-sm font-medium">{t('chat.members')}</label>
            
            {isAdmin && (
              <div className="relative">
                <Search className="absolute left-3 top-1/2 -translate-y-1/2 h-4 w-4 text-muted-foreground" />
                <Input className="pl-9" placeholder={t('chat.addMember')} value={searchQuery} onChange={e => setSearchQuery(e.target.value)} />
              </div>
            )}
            
            {isAdmin && searchResults.length > 0 && searchQuery.length >= 2 && (
              <div className="max-h-32 overflow-y-auto border rounded divide-y bg-background">
                {searchResults.map(u => {
                  const alreadyMember = members.some(m => m.id === u.id);
                  return (
                    <div key={u.id} className="flex items-center justify-between p-2 hover:bg-accent cursor-pointer" onClick={() => !alreadyMember && handleAddMember(u.username)}>
                      <span className="text-sm">{u.display_name || u.username}</span>
                      {alreadyMember ? (
                        <span className="text-xs text-muted-foreground">В группе</span>
                      ) : (
                        <span className="text-xs text-primary">+ Add</span>
                      )}
                    </div>
                  );
                })}
              </div>
            )}

            <div className="max-h-40 overflow-y-auto space-y-1 mt-2">
              {members.map(m => (
                <div key={m.id} className="flex items-center justify-between p-2 bg-muted/50 rounded-md">
                  <div className="flex items-center gap-2">
                    <div className="w-6 h-6 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden">
                        {m.avatar_url ? <img src={getServerUrl(m.avatar_url)} className="w-full h-full object-cover" /> : <span className="text-[10px]">{m.username[0].toUpperCase()}</span>}
                    </div>
                    <div className="flex flex-col">
                      <span className="text-sm font-medium flex items-center gap-1">
                        {m.display_name || m.username} 
                        {m.id === user?.id && <span className="text-xs text-muted-foreground font-normal">({t('chat.you')})</span>}
                        {m.role === 'admin' && <ShieldCheck className="h-3 w-3 text-primary ml-1" title="Admin" />}
                      </span>
                    </div>
                  </div>
                  {isAdmin && m.id !== user?.id && m.role !== 'admin' && (
                    <Button variant="ghost" size="icon" className="h-6 w-6 text-destructive" onClick={() => handleRemoveMember(m.username)}>
                      <UserMinus className="h-4 w-4" />
                    </Button>
                  )}
                </div>
              ))}
            </div>
          </div>

          <div className="pt-4 flex">
            <Button variant="destructive" className="w-full" onClick={handleLeaveGroup}>
              <LogOut className="h-4 w-4 mr-2" /> {t('chat.leaveGroup')}
            </Button>
          </div>
        </Card>
      </motion.div>
    </div>
  );
};