import { AnimatePresence, motion } from 'framer-motion';
import { useEffect, useState } from 'react';
import { useLanguage } from '@/i18n/LanguageContext';
import { AuthForm, type AuthMode } from './AuthForm';
import { AuthLayout } from './AuthLayout';
import { LanguageSwitcher, ThemeToggle } from './Preferences';

export const AuthScreen = () => {
  const [mode, setMode] = useState<AuthMode>('login');
  const { t } = useLanguage();
  const isLogin = mode === 'login';
  const title = t(isLogin ? 'auth.login' : 'auth.register');

  useEffect(() => { document.title = `${title} | ${t('appName')}`; }, [title, t]);

  return (
    <AuthLayout title={title}>
      <div className="absolute top-4 right-4 flex gap-1">
        <ThemeToggle />
        <LanguageSwitcher />
      </div>
      <AnimatePresence mode="wait">
        <motion.div key={mode} initial={{ opacity: 0, x: 20 }} animate={{ opacity: 1, x: 0 }} exit={{ opacity: 0, x: -20 }}>
          <AuthForm mode={mode} />
          <p className="text-center mt-6 text-sm text-muted-foreground">
            {t(isLogin ? 'auth.noAccount' : 'auth.hasAccount')}{' '}
            <button type="button" onClick={() => setMode(isLogin ? 'register' : 'login')} className="text-primary hover:underline font-medium">
              {t(isLogin ? 'auth.registerButton' : 'auth.loginButton')}
            </button>
          </p>
        </motion.div>
      </AnimatePresence>
    </AuthLayout>
  );
};
