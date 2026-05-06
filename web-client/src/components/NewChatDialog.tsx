import React, { useState, useCallback, useEffect } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card } from '@/components/ui/card';
import { motion, AnimatePresence } from 'framer-motion';
import { Search, UserPlus, X } from 'lucide-react';
import { debounce } from '@/lib/utils';

interface User {
  id: number;
  username: string;
  display_name?: string;
  status: 'online' | 'offline' | 'away' | 'busy';
  avatar_url?: string;
}

interface NewChatDialogProps {
  isOpen: boolean;
  onClose: () => void;
  onChatCreated: (username: string) => void;
  existingChats: string[]; // список уже открытых чатов (username)
}

export const NewChatDialog: React.FC<NewChatDialogProps> = ({ isOpen, onClose, onChatCreated, existingChats }) => {
  const [query, setQuery] = useState('');
  const [users, setUsers] = useState<User[]>([]);
  const [loading, setLoading] = useState(false);
  const { send, on, off } = useSocket();
  const { t } = useLanguage();

  const searchUsers = useCallback(
    debounce(async (q: string) => {
      if (q.length < 2) {
        setUsers([]);
        return;
      }
      setLoading(true);
      send(`SEARCH_USERS ${q}`);
    }, 300),
    [send]
  );

  useEffect(() => {
    const handleSearchResult = (payload: string, multiline?: string) => {
      setLoading(false);
      if (multiline) {
        try {
          const results = JSON.parse(multiline);
          setUsers(results);
        } catch (e) {
          setUsers([]);
        }
      } else {
        setUsers([]);
      }
    };

    on('SEARCH_RESULT', handleSearchResult);
    on('JSON', (_, multiline) => {
      setLoading(false);
      if (multiline) {
        try {
          const results = JSON.parse(multiline);
          setUsers(results);
        } catch { setUsers([]); }
      }
    });
    return () => {
      off('SEARCH_RESULT');
      off('JSON');
    };
  }, [on, off]);

  useEffect(() => {
    searchUsers(query);
  }, [query, searchUsers]);

  const handleSelectUser = (username: string) => {
    onChatCreated(username);
    onClose();
    setQuery('');
    setUsers([]);
  };

  if (!isOpen) return null;

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50">
      <motion.div
        initial={{ opacity: 0, scale: 0.95 }}
        animate={{ opacity: 1, scale: 1 }}
        exit={{ opacity: 0, scale: 0.95 }}
        className="w-full max-w-md p-4"
      >
        <Card className="p-4">
          <div className="flex items-center justify-between mb-4">
            <h3 className="font-semibold text-lg">{t('chat.newChat')}</h3>
            <Button variant="ghost" size="icon" onClick={onClose}>
              <X className="h-4 w-4" />
            </Button>
          </div>
          <div className="relative">
            <Search className="absolute left-3 top-1/2 -translate-y-1/2 h-4 w-4 text-muted-foreground" />
            <Input
              className="pl-9"
              placeholder={t('chat.searchPlaceholder')}
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              autoFocus
            />
          </div>
          <div className="mt-4 max-h-64 overflow-y-auto space-y-1">
            <AnimatePresence>
              {loading && <p className="text-sm text-muted-foreground text-center py-2">{t('common.loading')}</p>}
              {!loading && query.length >= 2 && users.length === 0 && (
                <p className="text-sm text-muted-foreground text-center py-2">{t('chat.noUsersFound')}</p>
              )}
              {users.map((user) => {
                const isExisting = existingChats.includes(user.username);
                return (
                  <motion.div
                    key={user.id}
                    initial={{ opacity: 0 }}
                    animate={{ opacity: 1 }}
                    exit={{ opacity: 0 }}
                    className="flex items-center justify-between p-2 hover:bg-accent rounded-md cursor-pointer"
                    onClick={() => handleSelectUser(user.username)}
                  >
                    <div className="flex items-center gap-2">
                      <div className="w-8 h-8 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden">
                        {user.avatar_url ? (
                          <img src={user.avatar_url} alt="" className="w-full h-full object-cover" />
                        ) : (
                          <span className="text-sm font-medium text-primary">
                            {user.username[0].toUpperCase()}
                          </span>
                        )}
                      </div>
                      <div>
                        <span>{user.display_name || user.username}</span>
                        <p className="text-xs text-muted-foreground">@{user.username}</p>
                      </div>
                    </div>
                    {isExisting && <span className="text-xs text-muted-foreground">{t('chat.alreadyExists')}</span>}
                  </motion.div>
                );
              })}
            </AnimatePresence>
          </div>
        </Card>
      </motion.div>
    </div>
  );
};