import React, { useState, useEffect } from 'react';
import { useAuth } from '@/contexts/AuthContext';
import { useSocket } from '@/contexts/SocketContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from '@/components/ui/card';
import { useForm } from 'react-hook-form';
import { zodResolver } from '@hookform/resolvers/zod';
import { z } from 'zod';
import toast from 'react-hot-toast';
import { motion } from 'framer-motion';
import { ArrowLeft, Camera, KeyRound } from 'lucide-react';

interface ProfilePageProps {
  onBack: () => void;
}

const MAX_AVATAR_SIZE = 1024 * 1024;

const profileSchema = z.object({
  displayName: z.string().min(1, 'Display name is required').max(50),
  avatar: z.string().optional(),
});

const passwordSchema = z.object({
  currentPassword: z.string().min(1, 'Current password is required'),
  newPassword: z.string().min(6, 'Password must be at least 6 characters'),
  confirmPassword: z.string(),
}).refine(data => data.newPassword === data.confirmPassword, {
  message: "Passwords don't match",
  path: ['confirmPassword'],
});

type ProfileFormData = z.infer<typeof profileSchema>;
type PasswordFormData = z.infer<typeof passwordSchema>;

export const ProfilePage: React.FC<ProfilePageProps> = ({ onBack }) => {
  const { user, updateProfile, changePassword } = useAuth();
  
  const { on, off, send } = useSocket(); 
  const { t } = useLanguage();
  
  const [isChangingPassword, setIsChangingPassword] = useState(false);
  const [avatarPreview, setAvatarPreview] = useState<string | undefined>(user?.avatar);
  const [isUploading, setIsUploading] = useState(false);
  const [imageError, setImageError] = useState(false);

  const profileForm = useForm<ProfileFormData>({
    resolver: zodResolver(profileSchema),
    defaultValues: {
      displayName: user?.displayName || '',
      avatar: user?.avatar || '',
    },
  });

  useEffect(() => {
    if (user) {
      profileForm.reset({
        displayName: user.displayName || '',
        avatar: user.avatar || '',
      });
      setAvatarPreview(user.avatar);
      setImageError(false);
    }
  }, [user, profileForm]);

  useEffect(() => {
    const handleOk = (payload: string) => {
      if (payload.includes('Profile updated')) {
        toast.success(t('profile.updateSuccess'));
        setIsUploading(false);
        profileForm.reset({}, { keepValues: true }); 
        
        setTimeout(() => {
          send('GET_CHATS');
          send('GET_PROFILE'); 
        }, 300);
      }
    };

    const handleError = (payload: string) => {
      if (payload.includes('Update failed')) {
        toast.error(t('profile.updateError'));
        setIsUploading(false);
      }
    };

    on('OK', handleOk);
    on('ERROR', handleError);

    return () => {
      off('OK', handleOk);
      off('ERROR', handleError);
    };
  }, [on, off, send, t, profileForm]);

  const passwordForm = useForm<PasswordFormData>({
    resolver: zodResolver(passwordSchema),
    defaultValues: {
      currentPassword: '',
      newPassword: '',
      confirmPassword: '',
    },
  });

  const onProfileSubmit = async (data: ProfileFormData) => {
    setIsUploading(true);
    try {
      await updateProfile({ 
        displayName: data.displayName,
        avatar: data.avatar 
      });
    } catch (error) {
      setIsUploading(false);
    }
  };

  const onPasswordSubmit = async (data: PasswordFormData) => {
    try {
      await changePassword(data.currentPassword, data.newPassword);
      toast.success(t('profile.passwordChanged'));
      passwordForm.reset();
      setIsChangingPassword(false);
    } catch (error) {
      toast.error(t('profile.passwordError'));
    }
  };

  const handleAvatarChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;

    if (!file.type.startsWith('image/')) {
      toast.error(t('profile.invalidImageType'));
      return;
    }

    if (file.size > MAX_AVATAR_SIZE) {
      toast.error(t('profile.imageTooLarge'));
      return;
    }

    const reader = new FileReader();
    reader.onloadend = () => {
      const base64 = reader.result as string;
      setAvatarPreview(base64);
      profileForm.setValue('avatar', base64, { shouldDirty: true });
      setImageError(false);
    };
    reader.readAsDataURL(file);
  };

  const handleImageError = () => {
    setImageError(true);
  };

  if (!user) return null;

  return (
    <div className="min-h-screen bg-muted/40 p-4">
      <div className="max-w-2xl mx-auto space-y-6">
        <div className="flex items-center gap-4">
          <Button variant="ghost" size="icon" onClick={onBack}>
            <ArrowLeft className="h-5 w-5" />
          </Button>
          <h1 className="text-2xl font-bold">{t('profile.title')}</h1>
        </div>

        <Card>
          <CardHeader>
            <CardTitle>{t('profile.editProfile')}</CardTitle>
            <CardDescription>{t('profile.editDescription')}</CardDescription>
          </CardHeader>
          <CardContent>
            <form onSubmit={profileForm.handleSubmit(onProfileSubmit)} className="space-y-6">
              <div className="flex flex-col items-center gap-4">
                <div className="relative">
                  <div className="w-24 h-24 rounded-full bg-primary/10 flex items-center justify-center overflow-hidden border-2 border-border">
                    {avatarPreview && !imageError ? (
                      <img 
                        src={avatarPreview} 
                        alt="Avatar" 
                        className="w-full h-full object-cover"
                        onError={handleImageError}
                      />
                    ) : (
                      <span className="text-3xl font-medium text-primary">
                        {user.username[0].toUpperCase()}
                      </span>
                    )}
                  </div>
                  <label htmlFor="avatar-upload" className="absolute bottom-0 right-0 p-1 bg-primary rounded-full cursor-pointer hover:bg-primary/90 transition-colors">
                    <Camera className="h-4 w-4 text-primary-foreground" />
                    <input
                      id="avatar-upload"
                      type="file"
                      accept="image/*"
                      className="hidden"
                      onChange={handleAvatarChange}
                      disabled={isUploading}
                    />
                  </label>
                </div>
                <p className="text-xs text-muted-foreground">{t('profile.clickToChangeAvatar')}</p>
              </div>

              <div className="space-y-2">
                <label className="text-sm font-medium">{t('profile.username')}</label>
                <Input value={user.username} disabled />
                <p className="text-xs text-muted-foreground">{t('profile.usernameLocked')}</p>
              </div>

              <div className="space-y-2">
                <label className="text-sm font-medium">{t('profile.displayName')}</label>
                <Input {...profileForm.register('displayName')} disabled={isUploading} />
                {profileForm.formState.errors.displayName && (
                  <p className="text-sm text-destructive">{profileForm.formState.errors.displayName.message}</p>
                )}
              </div>

              <Button type="submit" disabled={isUploading || !profileForm.formState.isDirty}>
                {isUploading ? t('common.saving') : t('profile.saveChanges')}
              </Button>
            </form>
          </CardContent>
        </Card>

        <Card>
          <CardHeader>
            <CardTitle>{t('profile.security')}</CardTitle>
            <CardDescription>{t('profile.changePasswordDesc')}</CardDescription>
          </CardHeader>
          <CardContent>
            {!isChangingPassword ? (
              <Button variant="outline" onClick={() => setIsChangingPassword(true)}>
                <KeyRound className="mr-2 h-4 w-4" />
                {t('profile.changePassword')}
              </Button>
            ) : (
              <motion.form
                initial={{ opacity: 0, y: -10 }}
                animate={{ opacity: 1, y: 0 }}
                onSubmit={passwordForm.handleSubmit(onPasswordSubmit)}
                className="space-y-4"
              >
                <div className="space-y-2">
                  <label className="text-sm font-medium">{t('profile.currentPassword')}</label>
                  <Input type="password" {...passwordForm.register('currentPassword')} />
                  {passwordForm.formState.errors.currentPassword && (
                    <p className="text-sm text-destructive">{passwordForm.formState.errors.currentPassword.message}</p>
                  )}
                </div>
                <div className="space-y-2">
                  <label className="text-sm font-medium">{t('profile.newPassword')}</label>
                  <Input type="password" {...passwordForm.register('newPassword')} />
                  {passwordForm.formState.errors.newPassword && (
                    <p className="text-sm text-destructive">{passwordForm.formState.errors.newPassword.message}</p>
                  )}
                </div>
                <div className="space-y-2">
                  <label className="text-sm font-medium">{t('profile.confirmPassword')}</label>
                  <Input type="password" {...passwordForm.register('confirmPassword')} />
                  {passwordForm.formState.errors.confirmPassword && (
                    <p className="text-sm text-destructive">{passwordForm.formState.errors.confirmPassword.message}</p>
                  )}
                </div>
                <div className="flex gap-2">
                  <Button type="submit" disabled={passwordForm.formState.isSubmitting}>
                    {t('profile.updatePassword')}
                  </Button>
                  <Button type="button" variant="ghost" onClick={() => setIsChangingPassword(false)}>
                    {t('common.cancel')}
                  </Button>
                </div>
              </motion.form>
            )}
          </CardContent>
        </Card>
      </div>
    </div>
  );
};