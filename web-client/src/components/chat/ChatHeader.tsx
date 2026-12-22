import { ShieldAlert, ShieldCheck } from 'lucide-react';
import { useEffect, useState } from 'react';
import { SafetyNumberDialog } from '@/components/dialogs/SecurityDialogs';
import { Avatar } from '@/components/ui/avatar';
import { Button } from '@/components/ui/button';
import { useE2EE } from '@/contexts/E2EEContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { safetyNumber } from '@/services/crypto';
import type { Chat } from '@/types';
import { formatLastSeen } from '@/utils/dates';

/** Header of a private chat: presence, the safety number and the warning about a changed key. */
export const PrivateChatHeader = ({ chat, username }: { chat: Chat; username: string }) => {
  const { t, locale } = useLanguage();
  const { identity, changedContacts, refreshContactKey, acceptContactKey } = useE2EE();
  const [contactKey, setContactKey] = useState<string | null>(null);
  const [isVerifying, setIsVerifying] = useState(false);

  useEffect(() => {
    let cancelled = false;
    refreshContactKey(username)
      .then(key => { if (!cancelled) setContactKey(key); })
      .catch(() => undefined); // no connection: the next sign-in repeats the check
    return () => { cancelled = true; };
  }, [username, identity, refreshContactKey]);

  let status = t('chat.offline');
  if (chat.isOnline) status = t('chat.online');
  else if (chat.lastSeen) status = formatLastSeen(chat.lastSeen, locale, t);

  return (
    <>
      <header className="border-b px-4 py-3 flex items-center gap-3">
        <Avatar src={chat.avatar} name={chat.name} className="w-10 h-10" />
        <div className="flex-1 min-w-0">
          <h2 className="font-semibold truncate">{chat.name}</h2>
          <p className="text-xs text-muted-foreground">{status}</p>
        </div>
        <Button variant="ghost" size="icon" disabled={!identity || !contactKey} onClick={() => setIsVerifying(true)} title={t('security.verify')} aria-label={t('security.verify')}>
          <ShieldCheck className="h-5 w-5" />
        </Button>
      </header>

      {changedContacts.has(username) && (
        <div role="alert" className="flex items-center gap-3 px-4 py-3 text-sm bg-destructive/10 border-b border-destructive/30">
          <ShieldAlert className="h-5 w-5 text-destructive shrink-0" />
          <p className="flex-1">{t('security.keyChanged')}</p>
          <Button size="sm" variant="outline" onClick={() => acceptContactKey(username)}>{t('security.acceptKey')}</Button>
        </div>
      )}

      {isVerifying && identity && contactKey && (
        <SafetyNumberDialog
          name={chat.name}
          safetyNumber={safetyNumber(identity.publicKey, contactKey)}
          onClose={() => setIsVerifying(false)}
        />
      )}
    </>
  );
};

export const GroupChatHeader = ({ chat, onOpenSettings }: { chat: Chat; onOpenSettings: () => void }) => {
  const { t } = useLanguage();
  return (
    <button type="button" className="border-b px-4 py-3 flex items-center gap-3 text-left hover:bg-accent/50 transition-colors" onClick={onOpenSettings}>
      <Avatar src={chat.avatar} name={chat.name} className="w-10 h-10" />
      <span className="min-w-0">
        <span className="block font-semibold truncate">{chat.name}</span>
        <span className="block text-xs text-muted-foreground">{t('chat.groupChat')}</span>
      </span>
    </button>
  );
};
