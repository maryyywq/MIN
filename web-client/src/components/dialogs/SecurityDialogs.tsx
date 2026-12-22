import { useState } from 'react';
import toast from 'react-hot-toast';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Modal } from '@/components/ui/modal';
import { useE2EE } from '@/contexts/E2EEContext';
import { useLanguage } from '@/i18n/LanguageContext';

/** Shows the private key so that the user can move it to another device. */
export const RecoveryKeyDialog = ({ onClose }: { onClose: () => void }) => {
  const { identity } = useE2EE();
  const { t } = useLanguage();
  if (!identity) return null;

  const copy = async () => {
    await navigator.clipboard.writeText(identity.privateKey);
    toast.success(t('security.copied'));
  };

  return (
    <Modal title={t('security.recoveryKey')} onClose={onClose}>
      <p className="text-sm text-muted-foreground">{t('security.recoveryKeyHint')}</p>
      <code className="block p-3 rounded-md bg-muted text-sm break-all select-all">{identity.privateKey}</code>
      <Button className="w-full" onClick={copy}>{t('security.copy')}</Button>
    </Modal>
  );
};

/** Shown when the account has a key but this device does not. */
export const RestoreKeyDialog = () => {
  const { restoreIdentity, resetIdentity } = useE2EE();
  const { t } = useLanguage();
  const [recoveryKey, setRecoveryKey] = useState('');
  const [isInvalid, setIsInvalid] = useState(false);

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    setIsInvalid(!await restoreIdentity(recoveryKey));
  };

  return (
    <Modal title={t('security.restoreTitle')}>
      <form onSubmit={handleSubmit} className="space-y-3">
        <p className="text-sm text-muted-foreground">{t('security.restoreHint')}</p>
        <Input value={recoveryKey} onChange={e => setRecoveryKey(e.target.value)} placeholder={t('security.recoveryKey')} autoComplete="off" autoFocus />
        {isInvalid && <p className="text-sm text-destructive">{t('security.invalidRecoveryKey')}</p>}
        <Button type="submit" className="w-full" disabled={!recoveryKey.trim()}>{t('security.restore')}</Button>
      </form>
      <div className="border-t pt-4 space-y-3">
        <p className="text-sm text-muted-foreground">{t('security.resetHint')}</p>
        <Button variant="outline" className="w-full" onClick={resetIdentity}>{t('security.reset')}</Button>
      </div>
    </Modal>
  );
};

interface SafetyNumberDialogProps {
  name: string;
  safetyNumber: string;
  onClose: () => void;
}

export const SafetyNumberDialog = ({ name, safetyNumber, onClose }: SafetyNumberDialogProps) => {
  const { t } = useLanguage();
  return (
    <Modal title={t('security.verify')} onClose={onClose}>
      <p className="font-mono text-lg text-center tracking-wider p-3 rounded-md bg-muted">{safetyNumber}</p>
      <p className="text-sm text-muted-foreground">{t('security.safetyNumberHint', { name })}</p>
    </Modal>
  );
};
