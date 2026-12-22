import { ArrowLeft, Camera, KeyRound, ShieldCheck } from 'lucide-react';
import { useEffect, useState } from 'react';
import toast from 'react-hot-toast';
import { RecoveryKeyDialog } from '@/components/dialogs/SecurityDialogs';
import { Avatar } from '@/components/ui/avatar';
import { Button } from '@/components/ui/button';
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from '@/components/ui/card';
import { Input } from '@/components/ui/input';
import { useAuth } from '@/contexts/AuthContext';
import { useE2EE } from '@/contexts/E2EEContext';
import type { TranslationKey } from '@/i18n';
import { useLanguage } from '@/i18n/LanguageContext';
import { accountErrorKey, avatarProblem, readAsDataUrl } from '@/lib/utils';

const ProfileForm = () => {
  const { user, updateProfile } = useAuth();
  const { t } = useLanguage();
  // undefined means "not edited": the saved value is shown.
  const [editedName, setEditedName] = useState<string>();
  const [newAvatar, setNewAvatar] = useState<string>();
  const [isSaving, setIsSaving] = useState(false);
  if (!user) return null;

  const displayName = editedName ?? user.displayName ?? '';
  const isDirty = displayName !== (user.displayName ?? '') || newAvatar !== undefined;

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    setIsSaving(true);
    try {
      await updateProfile({ displayName: displayName.trim(), avatarData: newAvatar });
      setEditedName(undefined);
      setNewAvatar(undefined);
      toast.success(t('profile.updateSuccess'));
    } catch {
      toast.error(t('profile.updateError'));
    } finally {
      setIsSaving(false);
    }
  };

  const handleAvatar = async (file: File | undefined) => {
    if (!file) return;
    const problem = avatarProblem(file);
    if (problem) toast.error(t(problem));
    else setNewAvatar(await readAsDataUrl(file));
  };

  return (
    <form onSubmit={handleSubmit} className="space-y-6">
      <div className="flex flex-col items-center gap-4">
        <div className="relative">
          <Avatar src={newAvatar ?? user.avatar} name={user.username} className="w-24 h-24 text-3xl border-2 border-border" />
          <label className="absolute bottom-0 right-0 p-1 bg-primary rounded-full cursor-pointer hover:bg-primary/90 focus-within:ring-2 ring-ring transition-colors">
            <Camera className="h-4 w-4 text-primary-foreground" />
            <input type="file" accept="image/*" className="sr-only" disabled={isSaving} onChange={e => handleAvatar(e.target.files?.[0])} />
          </label>
        </div>
        <p className="text-xs text-muted-foreground">{t('profile.clickToChangeAvatar')}</p>
      </div>

      <label className="block space-y-2">
        <span className="text-sm font-medium">{t('profile.username')}</span>
        <Input value={user.username} disabled />
        <span className="block text-xs text-muted-foreground">{t('profile.usernameLocked')}</span>
      </label>

      <label className="block space-y-2">
        <span className="text-sm font-medium">{t('profile.displayName')}</span>
        <Input value={displayName} onChange={e => setEditedName(e.target.value)} maxLength={50} disabled={isSaving} required />
      </label>

      <Button type="submit" disabled={isSaving || !isDirty || !displayName.trim()}>
        {isSaving ? t('common.saving') : t('profile.saveChanges')}
      </Button>
    </form>
  );
};

const PasswordForm = ({ onClose }: { onClose: () => void }) => {
  const { changePassword } = useAuth();
  const { t } = useLanguage();
  const [current, setCurrent] = useState('');
  const [next, setNext] = useState('');
  const [confirmation, setConfirmation] = useState('');
  const [error, setError] = useState<TranslationKey | null>(null);
  const [isSaving, setIsSaving] = useState(false);

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    if (next !== confirmation) {
      setError('errors.passwordsDiffer');
      return;
    }
    setError(null);
    setIsSaving(true);
    try {
      await changePassword(current, next);
      toast.success(t('profile.passwordChanged'));
      onClose();
    } catch (err) {
      setError(accountErrorKey(err));
      setIsSaving(false);
    }
  };

  const fields = [
    { label: 'profile.currentPassword', value: current, onChange: setCurrent, autoComplete: 'current-password' },
    { label: 'profile.newPassword', value: next, onChange: setNext, autoComplete: 'new-password' },
    { label: 'profile.confirmPassword', value: confirmation, onChange: setConfirmation, autoComplete: 'new-password' },
  ] as const;

  return (
    <form onSubmit={handleSubmit} className="space-y-4">
      {fields.map(({ label, value, onChange, autoComplete }) => (
        <label key={label} className="block space-y-2">
          <span className="text-sm font-medium">{t(label)}</span>
          <Input type="password" value={value} onChange={e => onChange(e.target.value)} autoComplete={autoComplete} required />
        </label>
      ))}
      {error && <p role="alert" className="text-sm text-destructive">{t(error)}</p>}
      <div className="flex gap-2">
        <Button type="submit" disabled={isSaving}>{t('profile.updatePassword')}</Button>
        <Button type="button" variant="ghost" onClick={onClose}>{t('common.cancel')}</Button>
      </div>
    </form>
  );
};

export const ProfilePage = ({ onBack }: { onBack: () => void }) => {
  const { identity } = useE2EE();
  const { t } = useLanguage();
  const [isChangingPassword, setIsChangingPassword] = useState(false);
  const [isRecoveryKeyShown, setIsRecoveryKeyShown] = useState(false);

  useEffect(() => { document.title = `${t('profile.title')} | ${t('appName')}`; }, [t]);

  return (
    <div className="min-h-screen bg-muted/40 p-4">
      <div className="max-w-2xl mx-auto space-y-6">
        <div className="flex items-center gap-4">
          <Button variant="ghost" size="icon" onClick={onBack} aria-label={t('common.close')}><ArrowLeft className="h-5 w-5" /></Button>
          <h1 className="text-2xl font-bold">{t('profile.title')}</h1>
        </div>

        <Card>
          <CardHeader>
            <CardTitle>{t('profile.editProfile')}</CardTitle>
            <CardDescription>{t('profile.editDescription')}</CardDescription>
          </CardHeader>
          <CardContent><ProfileForm /></CardContent>
        </Card>

        <Card>
          <CardHeader>
            <CardTitle>{t('profile.security')}</CardTitle>
            <CardDescription>{t('profile.changePasswordDesc')}</CardDescription>
          </CardHeader>
          <CardContent>
            {isChangingPassword ? <PasswordForm onClose={() => setIsChangingPassword(false)} /> : (
              <div className="flex flex-wrap gap-2">
                <Button variant="outline" onClick={() => setIsChangingPassword(true)}>
                  <KeyRound className="mr-2 h-4 w-4" />{t('profile.changePassword')}
                </Button>
                <Button variant="outline" onClick={() => setIsRecoveryKeyShown(true)} disabled={!identity}>
                  <ShieldCheck className="mr-2 h-4 w-4" />{t('security.showRecoveryKey')}
                </Button>
              </div>
            )}
          </CardContent>
        </Card>
      </div>
      {isRecoveryKeyShown && <RecoveryKeyDialog onClose={() => setIsRecoveryKeyShown(false)} />}
    </div>
  );
};
