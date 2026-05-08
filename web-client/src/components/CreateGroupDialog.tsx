import React, { useState, useCallback, useEffect } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useAuth } from '@/contexts/AuthContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card } from '@/components/ui/card';
import { motion, AnimatePresence } from 'framer-motion';
import { X, Plus, Check, Search, Loader2 } from 'lucide-react';
import { debounce, getServerUrl } from '@/lib/utils';
import toast from 'react-hot-toast';
import sodium from 'libsodium-wrappers';

interface User {
  id: number;
  username: string;
  display_name?: string;
  avatar_url?: string;
}

interface CreateGroupDialogProps {
  isOpen: boolean;
  onClose: () => void;
  onGroupCreated: (groupId: number, groupName: string) => void;
}

export const CreateGroupDialog: React.FC<CreateGroupDialogProps> = ({ isOpen, onClose, onGroupCreated }) => {
  const [groupName, setGroupName] = useState('');
  const [selectedUsers, setSelectedUsers] = useState<User[]>([]);
  const [searchQuery, setSearchQuery] = useState('');
  const [searchResults, setSearchResults] = useState<User[]>([]);
  const [creating, setCreating] = useState(false);
  
  const { send, on, off } = useSocket();
  const { t } = useLanguage();
  const { saveGroupKeyLocally } = useGroupE2EE();
  const { publicKey, getPublicKeyForUser } = useE2EE();
  const { user } = useAuth();

  const searchUsers = useCallback(
    debounce(async (q: string) => {
      if (q.length < 2) {
        setSearchResults([]);
        return;
      }
      send(`SEARCH_USERS ${q}`);
    }, 300),
    [send]
  );

  useEffect(() => {
    if (!isOpen) return;

    const handleSearchResult = (payload: string) => {
      if (payload && payload.startsWith('[')) {
        try {
          const results = JSON.parse(payload);
          setSearchResults(results || []);
        } catch {
          setSearchResults([]);
        }
      }
    };

    on('SEARCH_RESULT', handleSearchResult);
    return () => off('SEARCH_RESULT', handleSearchResult);
  }, [isOpen, on, off]);

  useEffect(() => {
    if (isOpen && searchQuery.length >= 2) searchUsers(searchQuery);
    else setSearchResults([]);
  }, [searchQuery, isOpen, searchUsers]);

  const toggleUser = (u: User) => {
    setSelectedUsers(prev => {
      const exists = prev.find(item => item.id === u.id);
      if (exists) return prev.filter(item => item.id !== u.id);
      return [...prev, u];
    });
  };

  const handleCreate = async () => {
    if (!groupName.trim()) {
      toast.error(t('errors.requiredField'));
      return;
    }
    if (selectedUsers.length === 0) {
      toast.error('Добавьте хотя бы одного участника');
      return;
    }
    if (!publicKey) {
      toast.error('Ключи шифрования недоступны');
      return;
    }
    
    setCreating(true);
    try {
      const groupId = await new Promise<number>((resolve, reject) => {
        const handler = (payload: string) => {
          const gid = parseInt(payload);
          if (!isNaN(gid)) {
            off('OK', handler);
            resolve(gid);
          }
        };
        on('OK', handler);
        send(`CREATE_GROUP ${groupName}`);
        setTimeout(() => {
          off('OK', handler);
          reject(new Error('Timeout'));
        }, 5000);
      });

      await sodium.ready;
      const keyBytes = sodium.crypto_secretbox_keygen();
      const keyBase64 = sodium.to_base64(keyBytes);
      saveGroupKeyLocally(groupId, keyBase64);

      const pubKeyBytes = sodium.from_base64(publicKey);
      const encryptedSelf = sodium.crypto_box_seal(keyBytes, pubKeyBytes);
      const encKeySelfBase64 = sodium.to_base64(encryptedSelf);
      
      send(`ADD_GROUP_MEMBER ${groupId} ${user!.username} ${encKeySelfBase64}`);

      for (const u of selectedUsers) {
        const pubKeyStr = await getPublicKeyForUser(u.username);
        if (pubKeyStr) {
          const uPubKeyBytes = sodium.from_base64(pubKeyStr);
          const encryptedUser = sodium.crypto_box_seal(keyBytes, uPubKeyBytes);
          const encKeyUserBase64 = sodium.to_base64(encryptedUser);
          
          send(`ADD_GROUP_MEMBER ${groupId} ${u.username} ${encKeyUserBase64}`);
        }
      }

      onGroupCreated(groupId, groupName);
      toast.success(t('chat.groupCreated'));
      onClose();
      setGroupName('');
      setSelectedUsers([]);
      setSearchQuery('');
    } catch (err: any) {
      toast.error(err.message || 'Failed to create group');
    } finally {
      setCreating(false);
    }
  };

  if (!isOpen) return null;

  return (
    <AnimatePresence>
      <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50 p-4">
        <motion.div initial={{ opacity: 0, scale: 0.95 }} animate={{ opacity: 1, scale: 1 }} exit={{ opacity: 0, scale: 0.95 }} className="w-full max-w-md">
          <Card className="p-6">
            <div className="flex items-center justify-between mb-4 border-b pb-2">
              <h3 className="font-bold text-lg">{t('chat.createGroup')}</h3>
              <Button variant="ghost" size="icon" onClick={onClose}><X className="h-4 w-4" /></Button>
            </div>
            
            <div className="space-y-4">
              <div>
                <label className="text-sm font-medium mb-1 block">{t('chat.groupName')}</label>
                <Input placeholder={t('chat.groupName')} value={groupName} onChange={e => setGroupName(e.target.value)} autoFocus />
              </div>
              
              <div>
                <label className="text-sm font-medium mb-1 block">{t('chat.members')}</label>
                <div className="relative">
                  <Search className="absolute left-3 top-1/2 -translate-y-1/2 h-4 w-4 text-muted-foreground" />
                  <Input className="pl-9" placeholder={t('chat.searchPlaceholder')} value={searchQuery} onChange={e => setSearchQuery(e.target.value)} />
                </div>

                {searchResults.length > 0 && searchQuery.length >= 2 && (
                  <div className="max-h-32 overflow-y-auto mt-2 border rounded divide-y bg-background">
                    {searchResults.map(u => {
                      const isSelected = selectedUsers.some(sel => sel.id === u.id);
                      return (
                        <div key={u.id} className="flex items-center justify-between p-2 hover:bg-accent cursor-pointer transition-colors" onClick={() => toggleUser(u)}>
                          <div className="flex items-center gap-2">
                              <div className="w-6 h-6 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden">
                                  {u.avatar_url ? <img src={getServerUrl(u.avatar_url)} className="w-full h-full object-cover" /> : <span className="text-[10px] font-bold text-primary">{u.username[0].toUpperCase()}</span>}
                              </div>
                              <span className="text-sm font-medium">{u.display_name || u.username}</span>
                          </div>
                          {isSelected && <Check className="h-4 w-4 text-primary" />}
                        </div>
                      );
                    })}
                  </div>
                )}
              </div>

              {selectedUsers.length > 0 && (
                <div className="flex flex-wrap gap-1 bg-muted/30 p-2 rounded-md border border-border/50">
                  {selectedUsers.map(u => (
                    <span key={u.id} className="bg-primary/10 text-primary px-2 py-1 rounded-full text-xs font-medium flex items-center gap-1">
                      {u.display_name || u.username}
                      <X className="h-3 w-3 cursor-pointer hover:text-destructive transition-colors" onClick={() => toggleUser(u)} />
                    </span>
                  ))}
                </div>
              )}
              
              <Button className="w-full" onClick={handleCreate} disabled={creating || !groupName.trim() || selectedUsers.length === 0}>
                {creating ? <><Loader2 className="h-4 w-4 mr-2 animate-spin" /> {t('common.saving')}</> : <><Plus className="h-4 w-4 mr-2" /> {t('chat.createGroup')}</>}
              </Button>
            </div>
          </Card>
        </motion.div>
      </div>
    </AnimatePresence>
  );
};