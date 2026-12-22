import { LogOut, MessageCircle, User, UserPlus, Users } from 'lucide-react';
import { useEffect, useState } from 'react';
import { ChatArea } from '@/components/chat/ChatArea';
import { AboutDialog } from '@/components/dialogs/AboutDialog';
import { CreateGroupDialog } from '@/components/dialogs/CreateGroupDialog';
import { NewChatDialog } from '@/components/dialogs/NewChatDialog';
import { RestoreKeyDialog } from '@/components/dialogs/SecurityDialogs';
import { Button } from '@/components/ui/button';
import { useAuth } from '@/contexts/AuthContext';
import { useE2EE } from '@/contexts/E2EEContext';
import { useChats } from '@/hooks/useChats';
import { useLanguage } from '@/i18n/LanguageContext';
import { chatKey, type Chat, type ChatRef } from '@/types';
import { ChatList } from './ChatList';
import { LanguageSwitcher, ThemeToggle } from './Preferences';
import { ProfilePage } from './ProfilePage';

type Dialog = 'newChat' | 'createGroup' | 'about';

/** The main screen of a signed-in user. */
export const Messenger = ({ userId }: { userId: number }) => {
  const { logout } = useAuth();
  const { isIdentityMissing } = useE2EE();
  const { t } = useLanguage();
  const { chats, refetch } = useChats();
  const [selected, setSelected] = useState<ChatRef | null>(null);
  const [isProfileOpen, setIsProfileOpen] = useState(false);
  const [dialog, setDialog] = useState<Dialog | null>(null);
  const closeDialog = () => setDialog(null);

  const selectedKey = selected && chatKey(selected);
  // A chat without messages is not in the list yet.
  const selectedChat: Chat | null = selected && (
    chats.find(chat => chatKey(chat.ref) === selectedKey)
    ?? { ref: selected, name: selected.type === 'private' ? selected.username : t('chat.groupChat'), isOnline: false }
  );
  const chatName = selectedChat?.name;

  useEffect(() => {
    if (!isProfileOpen) document.title = chatName ? `${chatName} | ${t('appName')}` : t('appName');
  }, [isProfileOpen, chatName, t]);

  if (isProfileOpen) return <ProfilePage onBack={() => setIsProfileOpen(false)} />;

  return (
    <div className="flex h-full bg-background text-foreground transition-colors duration-300">
      <aside className="w-80 border-r flex flex-col bg-card">
        <div className="p-4 border-b space-y-3">
          <div className="flex items-center justify-between">
            <h1 className="font-bold text-xl">
              <button type="button" className="hover:opacity-70 transition-opacity bg-gradient-to-r from-primary to-primary/60 bg-clip-text text-transparent" onClick={() => setDialog('about')}>
                {t('appName')}
              </button>
            </h1>
            <div className="flex items-center gap-1">
              <ThemeToggle />
              <LanguageSwitcher />
              <Button variant="ghost" size="icon" onClick={() => setIsProfileOpen(true)} aria-label={t('profile.title')}><User className="h-5 w-5" /></Button>
              <Button variant="ghost" size="icon" onClick={logout} aria-label={t('auth.logout')}><LogOut className="h-5 w-5" /></Button>
            </div>
          </div>
          <div className="flex gap-2">
            <Button variant="outline" size="sm" className="flex-1" onClick={() => setDialog('newChat')}>
              <UserPlus className="h-4 w-4 mr-2" />{t('chat.newChat')}
            </Button>
            <Button variant="outline" size="sm" className="flex-1" onClick={() => setDialog('createGroup')}>
              <Users className="h-4 w-4 mr-2" />{t('chat.createGroup')}
            </Button>
          </div>
        </div>
        <div className="flex-1 overflow-hidden">
          <ChatList chats={chats} selected={selected} onSelect={setSelected} />
        </div>
      </aside>

      <main className="flex-1 min-w-0">
        {selectedChat ? (
          <ChatArea
            key={selectedKey}
            chat={selectedChat}
            currentUserId={userId}
            onChatChanged={refetch}
            onLeft={() => { setSelected(null); refetch(); }}
          />
        ) : (
          <div className="h-full flex flex-col items-center justify-center text-muted-foreground bg-muted/10">
            <div className="w-24 h-24 mb-6 bg-primary/10 rounded-full flex items-center justify-center text-primary/40 shadow-inner">
              <MessageCircle className="w-12 h-12" />
            </div>
            <p className="text-lg font-medium text-foreground/70">{t('chat.selectChat')}</p>
          </div>
        )}
      </main>

      {isIdentityMissing && <RestoreKeyDialog />}
      {dialog === 'newChat' && (
        <NewChatDialog
          onClose={closeDialog}
          onSelect={username => setSelected({ type: 'private', username })}
          existingUsernames={chats.flatMap(({ ref }) => ref.type === 'private' ? [ref.username] : [])}
        />
      )}
      {dialog === 'createGroup' && (
        <CreateGroupDialog onClose={() => { closeDialog(); refetch(); }} onCreated={id => setSelected({ type: 'group', id })} />
      )}
      {dialog === 'about' && <AboutDialog onClose={closeDialog} />}
    </div>
  );
};
