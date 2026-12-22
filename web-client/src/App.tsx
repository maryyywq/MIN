import { AuthScreen } from '@/components/AuthScreen';
import { ConnectionError } from '@/components/ConnectionError';
import { Messenger } from '@/components/Messenger';
import { Toaster } from '@/components/ui/toast';
import { AuthProvider, useAuth } from '@/contexts/AuthContext';
import { E2EEProvider } from '@/contexts/E2EEContext';
import { GroupE2EEProvider } from '@/contexts/GroupE2EEContext';
import { SocketProvider, useSocket } from '@/contexts/SocketContext';
import { ThemeProvider } from '@/contexts/ThemeContext';
import { LanguageProvider, useLanguage } from '@/i18n/LanguageContext';

const AppContent = () => {
  const { user, isRestoring } = useAuth();
  const { isConnected } = useSocket();
  const { t } = useLanguage();

  if (!user) {
    if (!isConnected) return <ConnectionError />;
    return isRestoring ? null : <AuthScreen />;
  }
  return (
    <div className="flex flex-col h-screen">
      {!isConnected && (
        <p role="status" className="bg-destructive text-destructive-foreground text-center text-sm py-1">{t('errors.connectionLost')}</p>
      )}
      <div className="flex-1 min-h-0 overflow-y-auto">
        <Messenger userId={user.id} />
      </div>
    </div>
  );
};

/** Remounts when the user changes, so that no keys of one account stay in memory for another. */
const EncryptionProviders = ({ children }: { children: React.ReactNode }) => {
  const { user } = useAuth();
  return (
    <E2EEProvider key={user?.id ?? 'guest'}>
      <GroupE2EEProvider>{children}</GroupE2EEProvider>
    </E2EEProvider>
  );
};

/** The order matters: every provider uses the ones around it. */
const App = () => (
  <ThemeProvider>
    <LanguageProvider>
      <SocketProvider>
        <AuthProvider>
          <EncryptionProviders>
            <AppContent />
          </EncryptionProviders>
          <Toaster />
        </AuthProvider>
      </SocketProvider>
    </LanguageProvider>
  </ThemeProvider>
);

export default App;
