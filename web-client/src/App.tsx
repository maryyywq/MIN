import React, { useState, useEffect, useCallback } from 'react';
import { AuthProvider, useAuth } from '@/contexts/AuthContext';
import { SocketProvider, useSocket } from '@/contexts/SocketContext';
import { LanguageProvider, useLanguage } from '@/i18n/LanguageContext';
import { E2EEProvider, useE2EE } from '@/contexts/E2EEContext';
import { GroupE2EEProvider, useGroupE2EE } from '@/contexts/GroupE2EEContext';
import { ThemeProvider, useTheme } from '@/contexts/ThemeContext';
import { LoginForm } from '@/components/LoginForm';
import { RegisterForm } from '@/components/RegisterForm';
import { ChatList } from '@/components/ChatList';
import { ChatArea } from '@/components/ChatArea';
import { AuthLayout } from '@/components/AuthLayout';
import { NewChatDialog } from '@/components/NewChatDialog';
import { CreateGroupDialog } from '@/components/CreateGroupDialog';
import { ProfilePage } from '@/components/ProfilePage';
import { AboutDialog } from '@/components/AboutDialog';
import { ConnectionError } from '@/components/ConnectionError';
import { Button } from '@/components/ui/button';
import { Toaster } from '@/components/ui/toast';
import { DropdownMenu, DropdownMenuContent, DropdownMenuItem, DropdownMenuTrigger } from '@/components/ui/dropdown-menu';
import { motion, AnimatePresence } from 'framer-motion';
import { Globe, UserPlus, User, LogOut, Users, Moon, Sun, MessageCircle } from 'lucide-react';
import { e2ee } from '@/services/e2ee';
import { getServerUrl } from '@/lib/utils';

const LanguageSwitcher: React.FC = () => {
  const { language, setLanguage } = useLanguage();
  const languages = [
    { code: 'en', label: 'English' },
    { code: 'ru', label: 'Русский' },
    { code: 'be', label: 'Беларуская' },
    { code: 'kk', label: 'Қазақша' },
    { code: 'fr', label: 'Français' },
  ];
  return (
    <DropdownMenu>
      <DropdownMenuTrigger asChild>
        <Button variant="ghost" size="icon"><Globe className="h-5 w-5" /></Button>
      </DropdownMenuTrigger>
      <DropdownMenuContent align="end">
        {languages.map(lang => (
          <DropdownMenuItem key={lang.code} onClick={() => setLanguage(lang.code as any)} className={language === lang.code ? 'bg-accent font-semibold' : ''}>
            {lang.label}
          </DropdownMenuItem>
        ))}
      </DropdownMenuContent>
    </DropdownMenu>
  );
};

const ThemeToggle: React.FC = () => {
  const { theme, toggleTheme } = useTheme();
  return (
    <Button variant="ghost" size="icon" onClick={toggleTheme} title="Сменить тему">
      {theme === 'dark' ? <Sun className="h-5 w-5" /> : <Moon className="h-5 w-5" />}
    </Button>
  );
};

const AppContent: React.FC = () => {
  const { user, logout, isNewUser, clearNewUserFlag } = useAuth();
  const { isConnected, send, on, off } = useSocket();
  const { t, language } = useLanguage(); 
  const { getGroupKey, decryptGroupMessage } = useGroupE2EE();
  const { getPublicKeyForUser } = useE2EE();

  const [selectedChat, setSelectedChat] = useState<string | null>(null);
  const [authMode, setAuthMode] = useState<'login' | 'register'>('login');
  const [contacts, setContacts] = useState<any[]>([]);
  const [isNewChatOpen, setIsNewChatOpen] = useState(false);
  const [isCreateGroupOpen, setIsCreateGroupOpen] = useState(false);
  const [showProfile, setShowProfile] = useState(false);
  const [isAboutOpen, setIsAboutOpen] = useState(false);
  const [chatsRequested, setChatsRequested] = useState(false);

  useEffect(() => {
    if (!user) document.title = `${authMode === 'login' ? t('auth.login') : t('auth.register')} | ${t('appName')}`;
    else if (showProfile) document.title = `${t('profile.title')} | ${t('appName')}`;
    else if (selectedChat) {
      const contact = contacts.find(c => c.username === selectedChat);
      document.title = `${contact?.name || 'Chat'} | ${t('appName')}`;
    } else document.title = t('appName');
  }, [user, authMode, showProfile, selectedChat, contacts, t]);

  useEffect(() => { if (!user) setChatsRequested(false); }, [user]);

  useEffect(() => { if (isConnected && user) send('GET_CHATS'); }, [language, isConnected, user, send]);

  const updateContactLastMessage = useCallback((username: string, newLastMessage?: { content: string; sentAt: string; deleted?: boolean }) => {
    setContacts(prev => {
      const updated = prev.map(c => c.username === username ? { ...c, lastMessage: newLastMessage } : c);
      return updated.sort((a, b) => {
        const timeA = a.lastMessage?.sentAt ? new Date(a.lastMessage.sentAt).getTime() : 0;
        const timeB = b.lastMessage?.sentAt ? new Date(b.lastMessage.sentAt).getTime() : 0;
        return timeB - timeA;
      });
    });
  }, []);

  const handleChats = useCallback(async (payload: string, multiline?: string) => {
    const jsonStr = (payload && payload.startsWith('[')) ? payload : (multiline || '');
    if (!jsonStr) return;

    try {
      const rawChats = JSON.parse(jsonStr);
      const processed = await Promise.all(rawChats.map(async (c: any) => {
        let lastContent = c.last_content || '';
        const isMine = c.last_sender_id === user?.id;
        let isSystem = false;

        if (c.last_deleted) {
          lastContent = t('chat.deletedMessage');
          isSystem = true;
        } else if (lastContent.startsWith('[E2E_META:') || lastContent.startsWith('[E2E_FILE:') || lastContent.startsWith('[FILE:')) {
          lastContent = `📎 ${t('chat.attachment')}`;
        } else if (lastContent) {
          if (c.chat_type === 'group') {
            try {
              const key = await getGroupKey(c.id);
              if (key) lastContent = await decryptGroupMessage(c.id, lastContent);
              else { lastContent = t('chat.encryptedMessage'); isSystem = true; }
            } catch (e) { 
              lastContent = t('chat.encryptedMessage'); 
              isSystem = true; 
            }
          } else {
            if (isMine) {
              const cachedText = localStorage.getItem('plaintext_' + c.last_msg_id);
              if (cachedText) {
                lastContent = cachedText;
              } else {
                lastContent = t('chat.encryptedMessage'); isSystem = true;
              }
            } else {
                try {
                  const otherKey = await getPublicKeyForUser(c.other_username);
                  // @ts-ignore
                  const { e2ee } = await import('@/services/e2ee');
                  if (otherKey) lastContent = e2ee.decryptMessage(lastContent, otherKey);
                  else { lastContent = t('chat.encryptedMessage'); isSystem = true; }
                } catch (e) { lastContent = t('chat.decryptionError'); isSystem = true; }
            }
          }
        }

        if (isMine && !c.last_deleted && !isSystem && !lastContent.startsWith('📎')) {
          lastContent = `${t('chat.you')}: ${lastContent}`;
        } else if (isMine && !c.last_deleted && !isSystem && lastContent.startsWith('📎')) {
          lastContent = `${t('chat.you')}: ${lastContent}`;
        }

        return {
          id: c.id,
          name: c.chat_type === 'group' ? (c.other_display_name || c.name || 'Group') : (c.other_display_name || c.other_username || 'Chat'),
          username: c.chat_type === 'group' ? `g:${c.id}:${c.other_display_name || c.name || 'Group'}` : c.other_username,
          avatar: getServerUrl(c.other_avatar_url || c.avatar_url),
          status: c.other_status || 'offline',
          lastSeen: c.other_last_seen,
          lastMessage: { content: lastContent, sentAt: c.last_sent_at },
          chatType: c.chat_type
        };
      }));

      processed.sort((a, b) => {
        const timeA = a.lastMessage?.sentAt ? new Date(a.lastMessage.sentAt).getTime() : 0;
        const timeB = b.lastMessage?.sentAt ? new Date(b.lastMessage.sentAt).getTime() : 0;
        return timeB - timeA;
      });

      setContacts(processed);
    } catch (e) {}
  }, [user, t, language, getGroupKey, decryptGroupMessage, getPublicKeyForUser]);

  useEffect(() => {
    on('CHATS', handleChats);
    return () => off('CHATS', handleChats);
  }, [on, off, handleChats]);

  useEffect(() => {
    const handleEvents = () => send('GET_CHATS');
    
    on('NEW_CHAT', handleEvents);
    on('GROUP_INVITE', handleEvents);
    on('MESSAGE_UPDATED', handleEvents);
    on('GROUP_KEY_UPDATED', handleEvents);
    on('NEW_MESSAGE', handleEvents);        
    on('GROUP_NEW_MESSAGE', handleEvents);  
    on('SENT', handleEvents);               
    
    return () => { 
        off('NEW_CHAT', handleEvents); 
        off('GROUP_INVITE', handleEvents); 
        off('MESSAGE_UPDATED', handleEvents); 
        off('GROUP_KEY_UPDATED', handleEvents); 
        off('NEW_MESSAGE', handleEvents);
        off('GROUP_NEW_MESSAGE', handleEvents);
        off('SENT', handleEvents);
    };
  }, [on, off, send]);

  useEffect(() => {
    if (user && isConnected && !chatsRequested) {
      send('GET_CHATS');
      setChatsRequested(true);
    }
  }, [user, isConnected, chatsRequested, send]);

  const handleSelectChat = (id: number) => {
    const contact = contacts.find(c => c.id === id);
    if (contact) setSelectedChat(contact.username);
  };

  const handleProfileBack = () => { setShowProfile(false); clearNewUserFlag(); };

  if (!isConnected) return <ConnectionError />;

  if (!user) {
    return (
      <AuthLayout title={authMode === 'login' ? t('auth.login') : t('auth.register')}>
        <div className="absolute top-4 right-4 flex gap-1">
          <ThemeToggle />
          <LanguageSwitcher />
        </div>
        <AnimatePresence mode="wait">
          {authMode === 'login' ? (
            <motion.div key="login" initial={{ opacity: 0, x: -20 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: 20 }}>
              <LoginForm />
              <p className="text-center mt-6 text-sm text-muted-foreground">{t('auth.noAccount')} <button onClick={() => setAuthMode('register')} className="text-primary hover:underline font-medium">{t('auth.registerButton')}</button></p>
            </motion.div>
          ) : (
            <motion.div key="register" initial={{ opacity: 0, x: 20 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: -20 }}>
              <RegisterForm />
              <p className="text-center mt-6 text-sm text-muted-foreground">{t('auth.hasAccount')} <button onClick={() => setAuthMode('login')} className="text-primary hover:underline font-medium">{t('auth.loginButton')}</button></p>
            </motion.div>
          )}
        </AnimatePresence>
      </AuthLayout>
    );
  }

  if (showProfile) return <ProfilePage onBack={handleProfileBack} />;

  return (
    <div className="flex h-screen bg-background text-foreground transition-colors duration-300">
      <div className="w-80 border-r flex flex-col bg-card">
        <div className="p-4 border-b space-y-3">
          <div className="flex items-center justify-between">
            <div className="flex items-center gap-2">
              <h1 className="font-bold text-xl cursor-pointer hover:opacity-70 transition-opacity bg-gradient-to-r from-primary to-primary/60 bg-clip-text text-transparent" onClick={() => setIsAboutOpen(true)}>
                {t('appName')}
              </h1>
            </div>
            <div className="flex items-center gap-1">
              <ThemeToggle />
              <LanguageSwitcher />
              <Button variant="ghost" size="icon" onClick={() => setShowProfile(true)}><User className="h-5 w-5" /></Button>
              <Button variant="ghost" size="icon" onClick={logout}><LogOut className="h-5 w-5" /></Button>
            </div>
          </div>
          <div className="flex gap-2">
            <Button variant="outline" size="sm" className="flex-1" onClick={() => setIsNewChatOpen(true)}>
              <UserPlus className="h-4 w-4 mr-2" />{t('chat.newChat')}
            </Button>
            <Button variant="outline" size="sm" className="flex-1" onClick={() => setIsCreateGroupOpen(true)}>
              <Users className="h-4 w-4 mr-2" />{t('chat.createGroup')}
            </Button>
          </div>
        </div>
        <div className="flex-1 overflow-hidden">
          <ChatList chats={contacts} selectedChatId={selectedChat ? contacts.find(c => c.username === selectedChat)?.id || null : null} onSelectChat={handleSelectChat} />
        </div>
      </div>
      <div className="flex-1 flex flex-col relative">
        {selectedChat ? (
          <ChatArea key={selectedChat} recipient={selectedChat} currentUserId={user.id} currentUser={user.username} contacts={contacts} updateContactLastMessage={updateContactLastMessage} />
        ) : (
          <div className="flex-1 flex flex-col items-center justify-center text-muted-foreground bg-muted/10">
            <div className="w-24 h-24 mb-6 bg-primary/10 rounded-full flex items-center justify-center text-primary/40 shadow-inner">
              <MessageCircle className="w-12 h-12" />
            </div>
            <p className="text-lg font-medium text-foreground/70">{t('chat.selectChat')}</p>
          </div>
        )}
      </div>
      
      <NewChatDialog isOpen={isNewChatOpen} onClose={() => setIsNewChatOpen(false)} onChatCreated={(u) => { setSelectedChat(u); setTimeout(() => send('GET_CHATS'), 300); }} existingChats={contacts.map(c => c.username)} />
      <CreateGroupDialog isOpen={isCreateGroupOpen} onClose={() => setIsCreateGroupOpen(false)} onGroupCreated={(id, name) => { setSelectedChat(`g:${id}:${name}`); send('GET_CHATS'); }} />
      <AboutDialog isOpen={isAboutOpen} onClose={() => setIsAboutOpen(false)} />
      <Toaster position="bottom-right" />
    </div>
  );
};

function App() {
  return (
    <ThemeProvider>
      <LanguageProvider>
        <SocketProvider>
          <E2EEProvider>
            <AuthProvider>
              <GroupE2EEProvider>
                <AppContent />
              </GroupE2EEProvider>
            </AuthProvider>
          </E2EEProvider>
        </SocketProvider>
      </LanguageProvider>
    </ThemeProvider>
  );
}

export default App;