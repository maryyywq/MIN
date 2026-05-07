import React, { useState, useEffect, useCallback } from 'react';
import { AuthProvider, useAuth } from '@/contexts/AuthContext';
import { SocketProvider, useSocket } from '@/contexts/SocketContext';
import { LanguageProvider, useLanguage } from '@/i18n/LanguageContext';
import { E2EEProvider, useE2EE } from '@/contexts/E2EEContext';
import { LoginForm } from '@/components/LoginForm';
import { RegisterForm } from '@/components/RegisterForm';
import { ChatList } from '@/components/ChatList';
import { ChatArea } from '@/components/ChatArea';
import { AuthLayout } from '@/components/AuthLayout';
import { NewChatDialog } from '@/components/NewChatDialog';
import { ProfilePage } from '@/components/ProfilePage';
import { ConnectionError } from '@/components/ConnectionError';
import { Button } from '@/components/ui/button';
import { Toaster } from '@/components/ui/toast';
import {
  DropdownMenu,
  DropdownMenuContent,
  DropdownMenuItem,
  DropdownMenuTrigger,
} from '@/components/ui/dropdown-menu';
import { motion, AnimatePresence } from 'framer-motion';
import { Globe, UserPlus, User, LogOut } from 'lucide-react';
import { e2ee } from '@/services/e2ee';

const LanguageSwitcher: React.FC = () => {
  const { language, setLanguage } = useLanguage();
  const languages = [
    { code: 'en', label: 'English' },
    { code: 'ru', label: 'Русский' },
  ];
  return (
    <DropdownMenu>
      <DropdownMenuTrigger asChild>
        <Button variant="ghost" size="icon">
          <Globe className="h-5 w-5" />
          <span className="sr-only">Switch language</span>
        </Button>
      </DropdownMenuTrigger>
      <DropdownMenuContent align="end">
        {languages.map((lang) => (
          <DropdownMenuItem
            key={lang.code}
            onClick={() => setLanguage(lang.code as 'en' | 'ru')}
            className={language === lang.code ? 'bg-accent' : ''}
          >
            {lang.label}
          </DropdownMenuItem>
        ))}
      </DropdownMenuContent>
    </DropdownMenu>
  );
};

const AppContent: React.FC = () => {
  const { user, logout, isNewUser, clearNewUserFlag } = useAuth();
  const { isConnected, send, on, off } = useSocket();
  const { t } = useLanguage();
  const { getPublicKeyForUser } = useE2EE();
  const [selectedChat, setSelectedChat] = useState<string | null>(null);
  const [authMode, setAuthMode] = useState<'login' | 'register'>('login');
  const [contacts, setContacts] = useState<{
    id: number;
    name: string;
    username: string;
    avatar?: string;
    status: 'online' | 'offline' | 'away' | 'busy';
    lastSeen?: string;
    lastMessage?: {
      content: string;
      sentAt: string;
      deleted?: boolean;
    };
    last_sender_id?: number;
    last_msg_id?: number;
  }[]>([]);
  const [isNewChatOpen, setIsNewChatOpen] = useState(false);
  const [showProfile, setShowProfile] = useState(false);
  const [chatsRequested, setChatsRequested] = useState(false);

  useEffect(() => {
    if (!user) setChatsRequested(false);
  }, [user]);

  // Оптимистичное обновление последнего сообщения в контактах
  const updateContactLastMessage = (
    username: string,
    newLastMessage?: { content: string; sentAt: string; deleted?: boolean }
  ) => {
    setContacts(prev =>
      prev.map(c =>
        c.username === username ? { ...c, lastMessage: newLastMessage } : c
      )
    );
  };

  useEffect(() => {
    const handleChats = async (payload: string, multiline?: string) => {
      const jsonStr = (payload && (payload.startsWith('[') || payload.startsWith('{'))) ? payload : (multiline || '');
      if (!jsonStr) {
        setContacts([]);
        return;
      }

      try {
        const chats = JSON.parse(jsonStr);
        const baseContacts = chats.map((c: any) => ({
          id: c.id,
          name: c.other_display_name || c.other_username,
          username: c.other_username,
          avatar: c.other_avatar_url,
          status: c.other_status || 'offline',
          lastSeen: c.other_last_seen,
          lastMessage: c.last_content ? {
            content: c.last_content,
            sentAt: c.last_sent_at,
            deleted: c.last_deleted,
          } : undefined,
          last_sender_id: c.last_sender_id,
          last_msg_id: c.last_msg_id,
        }));

        const decryptedContacts = await Promise.all(
          baseContacts.map(async (contact) => {
            if (!contact.lastMessage) return contact;
            if (contact.lastMessage.deleted) return contact;

            try {
              const isMine = contact.last_sender_id === user?.id;
              if (isMine) {
                const cached = localStorage.getItem(`plaintext_${contact.last_msg_id}`);
                if (cached) contact.lastMessage.content = cached;
                return contact;
              } else {
                const key = await getPublicKeyForUser(contact.username);
                if (key) {
                  const plain = e2ee.decryptMessage(contact.lastMessage.content, key);
                  contact.lastMessage.content = plain;
                }
                return contact;
              }
            } catch (e) {
              console.warn('Decrypt last message failed', e);
              return contact;
            }
          })
        );

        setContacts(decryptedContacts);
        console.log('📋 Loaded chats:', decryptedContacts);
      } catch (e) {
        console.error('Failed to parse chats', e);
        setContacts([]);
      }
    };
    on('CHATS', handleChats);
    return () => off('CHATS');
  }, [on, off, user?.id, getPublicKeyForUser]);

  useEffect(() => {
    const handleNewChat = (payload: string) => {
      console.log('📨 NEW_CHAT received for:', payload.trim());
      send('GET_CHATS');
    };
    on('NEW_CHAT', handleNewChat);
    return () => off('NEW_CHAT');
  }, [on, off, send]);

  useEffect(() => {
    if (user && isConnected && !chatsRequested) {
      console.log('📤 Sending GET_CHATS');
      send('GET_CHATS');
      setChatsRequested(true);
    }
  }, [user, isConnected, chatsRequested, send]);

  const handleCreateChat = useCallback((username: string) => {
    const existing = contacts.find(c => c.username === username);
    if (existing) {
      setSelectedChat(username);
    } else {
      send(`CREATE_CHAT ${username}`);
      setContacts(prev => [...prev, {
        id: Date.now(),
        name: username,
        username: username,
        status: 'offline',
      }]);
      setSelectedChat(username);
    }
    setIsNewChatOpen(false);
  }, [contacts, send]);

  const handleSelectChat = (username: string) => {
    setSelectedChat(username);
  };

  useEffect(() => {
    if (!user) {
      document.title = `${t('appName')} - ${authMode === 'login' ? t('auth.login') : t('auth.register')}`;
    } else {
      document.title = `${t('appName')} - ${user.displayName || user.username}`;
    }
  }, [user, authMode, t]);

  useEffect(() => {
    if (user && isNewUser) {
      setShowProfile(true);
    }
  }, [user, isNewUser]);

  const handleProfileBack = () => {
    setShowProfile(false);
    clearNewUserFlag();
  };

  if (!isConnected) {
    return <ConnectionError />;
  }

  if (!user) {
    return (
      <>
        <LanguageSwitcher />
        <AuthLayout title={authMode === 'login' ? t('auth.login') : t('auth.register')}>
          <AnimatePresence mode="wait">
            {authMode === 'login' ? (
              <motion.div key="login" initial={{ opacity: 0, x: -20 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: 20 }} transition={{ duration: 0.2 }}>
                <LoginForm />
                <p className="text-center mt-6 text-sm text-muted-foreground">
                  {t('auth.noAccount')}{' '}
                  <button onClick={() => setAuthMode('register')} className="text-primary hover:underline font-medium">
                    {t('auth.registerButton')}
                  </button>
                </p>
              </motion.div>
            ) : (
              <motion.div key="register" initial={{ opacity: 0, x: 20 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: -20 }} transition={{ duration: 0.2 }}>
                <RegisterForm />
                <p className="text-center mt-6 text-sm text-muted-foreground">
                  {t('auth.hasAccount')}{' '}
                  <button onClick={() => setAuthMode('login')} className="text-primary hover:underline font-medium">
                    {t('auth.loginButton')}
                  </button>
                </p>
              </motion.div>
            )}
          </AnimatePresence>
        </AuthLayout>
      </>
    );
  }

  if (showProfile) {
    return <ProfilePage onBack={handleProfileBack} />;
  }

  return (
    <div className="flex h-screen">
      <div className="w-80 border-r flex flex-col bg-card">
        <div className="p-4 border-b space-y-3">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <h1 className="font-semibold">{t('appName')}</h1>
            </div>
            <div className="flex items-center gap-1">
              <LanguageSwitcher />
              <Button variant="ghost" size="icon" onClick={() => setShowProfile(true)}>
                <User className="h-5 w-5" />
              </Button>
              <Button variant="ghost" size="icon" onClick={logout}>
                <LogOut className="h-5 w-5" />
              </Button>
            </div>
          </div>
          <div className="flex items-center gap-2">
            <Button variant="outline" size="sm" className="w-full" onClick={() => setIsNewChatOpen(true)}>
              <UserPlus className="h-4 w-4 mr-2" />
              {t('chat.newChat')}
            </Button>
          </div>
        </div>
        <div className="flex-1 overflow-hidden">
          <ChatList
            chats={contacts}
            selectedChatId={selectedChat ? contacts.find(c => c.username === selectedChat)?.id || null : null}
            onSelectChat={(id) => handleSelectChat(contacts.find(c => c.id === id)?.username || '')}
          />
        </div>
      </div>
      <div className="flex-1 flex flex-col">
        {selectedChat ? (
          <ChatArea
            recipient={selectedChat}
            currentUserId={user.id}
            currentUser={user.username}
            contacts={contacts}
            updateContactLastMessage={updateContactLastMessage}
          />
        ) : (
          <div className="flex-1 flex items-center justify-center text-muted-foreground">
            <p>{t('chat.selectChat')}</p>
          </div>
        )}
      </div>
      <NewChatDialog
        isOpen={isNewChatOpen}
        onClose={() => setIsNewChatOpen(false)}
        onChatCreated={handleCreateChat}
        existingChats={contacts.map(c => c.username)}
      />
    </div>
  );
};

function App() {
  return (
    <LanguageProvider>
      <SocketProvider>
        <E2EEProvider>
          <AuthProvider>
            <AppContent />
            <Toaster />
          </AuthProvider>
        </E2EEProvider>
      </SocketProvider>
    </LanguageProvider>
  );
}

export default App;