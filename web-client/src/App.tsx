import React, { useState, useEffect, useCallback } from 'react';
import { AuthProvider, useAuth } from '@/contexts/AuthContext';
import { SocketProvider, useSocket } from '@/contexts/SocketContext';
import { LanguageProvider, useLanguage } from '@/i18n/LanguageContext';
import { E2EEProvider } from '@/contexts/E2EEContext';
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
  const [selectedChat, setSelectedChat] = useState<string | null>(null);
  const [authMode, setAuthMode] = useState<'login' | 'register'>('login');
  const [contacts, setContacts] = useState<{ id: number; name: string; status: 'online' | 'offline' | 'away' | 'busy' }[]>([]);
  const [isNewChatOpen, setIsNewChatOpen] = useState(false);
  const [showProfile, setShowProfile] = useState(false);
  const [chatsRequested, setChatsRequested] = useState(false);

  // Сброс флага запроса чатов при разлогине
  useEffect(() => {
    if (!user) setChatsRequested(false);
  }, [user]);

  // Регистрируем обработчик CHATS как можно раньше
  useEffect(() => {
    const handleChats = (payload: string, multiline?: string) => {
      console.log('📋 CHATS payload:', payload, 'multiline:', multiline);
      const jsonStr = (payload && (payload.startsWith('[') || payload.startsWith('{'))) ? payload : (multiline || '');
      if (jsonStr) {
        try {
          const chats = JSON.parse(jsonStr);
          setContacts(chats.map((c: any) => ({
            id: c.id,
            name: c.other_username,
            status: c.status || 'offline'
          })));
        } catch (e) {
          console.error('Failed to parse chats', e);
          setContacts([]);
        }
      } else {
        setContacts([]);
      }
    };

    const handleJson = (_: string, multiline?: string) => {
      if (multiline && multiline.startsWith('[')) {
        // Это может быть список чатов
        try {
          const chats = JSON.parse(multiline);
          if (Array.isArray(chats) && chats.length > 0 && chats[0].other_username) {
            console.log('📋 Parsed chats from JSON:', chats);
            setContacts(chats.map((c: any) => ({
              id: c.id,
              name: c.other_username,
              status: c.status || 'offline'
            })));
          }
        } catch (e) {}
      }
    };

    on('CHATS', handleChats);
    on('JSON', handleJson);
    return () => {
      off('CHATS');
      off('JSON');
    };
  }, [on, off]);

  // Обработчик нового чата
  useEffect(() => {
    const handleNewChat = (payload: string) => {
      const username = payload.trim();
      console.log('📨 NEW_CHAT received for:', username);
      setContacts(prev => {
        if (prev.find(c => c.name === username)) return prev;
        return [...prev, { id: Date.now(), name: username, status: 'offline' }];
      });
    };
    on('NEW_CHAT', handleNewChat);
    return () => off('NEW_CHAT');
  }, [on, off]);

  // Запрашиваем чаты при подключении и наличии пользователя
  useEffect(() => {
    if (user && isConnected && !chatsRequested) {
      console.log('📤 Sending GET_CHATS');
      send('GET_CHATS');
      setChatsRequested(true);
    }
  }, [user, isConnected, chatsRequested, send]);

  // Обработчик создания чата
  const handleCreateChat = useCallback((username: string) => {
    const existing = contacts.find(c => c.name === username);
    if (existing) {
      setSelectedChat(username);
    } else {
      send(`CREATE_CHAT ${username}`);
      setContacts(prev => [...prev, { id: Date.now(), name: username, status: 'offline' }]);
      setSelectedChat(username);
    }
    setIsNewChatOpen(false);
  }, [contacts, send]);

  // Установка заголовка страницы
  useEffect(() => {
    if (!user) {
      document.title = `${t('appName')} - ${authMode === 'login' ? t('auth.login') : t('auth.register')}`;
    } else {
      document.title = `${t('appName')} - ${user.displayName || user.username}`;
    }
  }, [user, authMode, t]);

  // Показываем профиль только после регистрации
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
            key={`chatlist-${contacts.length}`}
            chats={contacts}
            selectedChatId={selectedChat ? parseInt(selectedChat) : null}
            onSelectChat={(id) => setSelectedChat(contacts.find(c => c.id === id)?.name || null)}
          />
        </div>
      </div>
      <div className="flex-1 flex flex-col">
        {selectedChat ? (
          <ChatArea recipient={selectedChat} currentUser={user.username} />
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
        existingChats={contacts.map(c => c.name)}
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