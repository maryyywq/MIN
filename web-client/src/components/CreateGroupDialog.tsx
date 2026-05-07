import React, { useState, useCallback, useEffect } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useAuth } from '@/contexts/AuthContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card } from '@/components/ui/card';
import { motion } from 'framer-motion';
import { X, Plus, Check, Search } from 'lucide-react';
import { debounce } from '@/lib/utils';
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
  const { createAndDistributeGroupKey, saveGroupKeyLocally } = useGroupE2EE();
  const { publicKey } = useE2EE();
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
    // ФИКС: Регистрируем обработчик ТОЛЬКО если диалог открытия
    // Это предотвращает конфликт с диалогом личного чата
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

    return () => {
      off('SEARCH_RESULT');
    };
  }, [isOpen, on, off]);

  useEffect(() => {
    if (isOpen && searchQuery.length >= 2) {
      searchUsers(searchQuery);
    } else {
      setSearchResults([]);
    }
  }, [searchQuery, isOpen, searchUsers]);

  const toggleUser = (user: User) => {
    setSelectedUsers(prev => {
      const exists = prev.find(u => u.id === user.id);
      if (exists) return prev.filter(u => u.id !== user.id);
      return [...prev, user];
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
      // 1. Создаём группу на сервере
      const groupId = await new Promise<number>((resolve, reject) => {
        const handler = (payload: string) => {
          const gid = parseInt(payload);
          if (!isNaN(gid)) resolve(gid);
          else reject(new Error(payload));
        };
        on('OK', handler);
        send(`CREATE_GROUP ${groupName}`);
        setTimeout(() => {
          off('OK', handler);
          reject(new Error('Timeout'));
        }, 5000);
      });

      // 2. Генерируем ключ группы
      await sodium.ready;
      const keyBytes = sodium.crypto_secretbox_keygen();
      const keyBase64 = sodium.to_base64(keyBytes);
      saveGroupKeyLocally(groupId, keyBase64);

      // 3. Отправляем зашифрованный ключ себе
      const pubKeyBytes = sodium.from_base64(publicKey);
      const encryptedSelf = sodium.crypto_box_seal(keyBytes, pubKeyBytes);
      const encKeySelfBase64 = sodium.to_base64(encryptedSelf);
      send(`INVITE_TO_GROUP ${groupId} ${user!.username} ${encKeySelfBase64}`);

      // 4. Приглашаем остальных и шлем им ключи
      const usernames = selectedUsers.map(u => u.username);
      await createAndDistributeGroupKey(groupId, usernames);

      onGroupCreated(groupId, groupName);
      toast.success(t('chat.groupCreated'));
      onClose();
      setGroupName('');
      setSelectedUsers([]);
    } catch (err: any) {
      toast.error(err.message || 'Failed to create group');
    } finally {
      setCreating(false);
    }
  };

  if (!isOpen) return null;

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50">
      <motion.div initial={{ opacity: 0, scale: 0.95 }} animate={{ opacity: 1, scale: 1 }} className="w-full max-w-md p-4">
        <Card className="p-4">
          <div className="flex items-center justify-between mb-4">
            <h3 className="font-semibold text-lg">{t('chat.createGroup')}</h3>
            <Button variant="ghost" size="icon" onClick={onClose}><X className="h-4 w-4" /></Button>
          </div>
          <Input
            placeholder={t('chat.groupName')}
            value={groupName}
            onChange={e => setGroupName(e.target.value)}
            className="mb-3"
            autoFocus
          />
          <div className="mb-3">
            <div className="relative">
              <Search className="absolute left-3 top-1/2 -translate-y-1/2 h-4 w-4 text-muted-foreground" />
              <Input
                className="pl-9"
                placeholder={t('chat.searchPlaceholder')}
                value={searchQuery}
                onChange={e => setSearchQuery(e.target.value)}
              />
            </div>
            {searchResults.length > 0 && (
              <div className="max-h-32 overflow-y-auto mt-1 border rounded divide-y">
                {searchResults.map(u => (
                  <div
                    key={u.id}
                    className="flex items-center justify-between p-2 hover:bg-accent cursor-pointer"
                    onClick={() => toggleUser(u)}
                  >
                    <div className="flex items-center gap-2">
                        <div className="w-6 h-6 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden">
                            {u.avatar_url ? <img src={u.avatar_url} className="w-full h-full object-cover" /> : <span className="text-[10px]">{u.username[0].toUpperCase()}</span>}
                        </div>
                        <span className="text-sm">{u.display_name || u.username}</span>
                    </div>
                    {selectedUsers.some(sel => sel.id === u.id) && <Check className="h-4 w-4 text-green-500" />}
                  </div>
                ))}
              </div>
            )}
          </div>
          {selectedUsers.length > 0 && (
            <div className="flex flex-wrap gap-1 mb-3">
              {selectedUsers.map(u => (
                <span key={u.id} className="bg-primary/20 text-primary px-2 py-0.5 rounded-full text-xs flex items-center gap-1">
                  {u.display_name || u.username}
                  <X className="h-3 w-3 cursor-pointer" onClick={() => toggleUser(u)} />
                </span>
              ))}
            </div>
          )}
          <Button
            className="w-full"
            onClick={handleCreate}
            disabled={creating || !groupName.trim() || selectedUsers.length === 0}
          >
            <Plus className="h-4 w-4 mr-2" />
            {creating ? t('common.saving') : t('chat.createGroup')}
          </Button>
        </Card>
      </motion.div>
    </div>
  );
};