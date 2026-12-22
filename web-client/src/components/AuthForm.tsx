import { motion } from 'framer-motion';
import { useState } from 'react';
import { Button } from '@/components/ui/button';
import { Card, CardContent, CardFooter } from '@/components/ui/card';
import { Input } from '@/components/ui/input';
import { useAuth } from '@/contexts/AuthContext';
import type { TranslationKey } from '@/i18n';
import { useLanguage } from '@/i18n/LanguageContext';
import { accountErrorKey } from '@/lib/utils';
import { isValidUsername } from '@/utils/username';

export type AuthMode = 'login' | 'register';

export const AuthForm = ({ mode }: { mode: AuthMode }) => {
  const [username, setUsername] = useState('');
  const [password, setPassword] = useState('');
  const [isLoading, setIsLoading] = useState(false);
  const [error, setError] = useState<TranslationKey | null>(null);
  const { login, register } = useAuth();
  const { t } = useLanguage();
  const isLogin = mode === 'login';

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    const name = username.trim();
    if (!isValidUsername(name)) {
      setError(isLogin ? 'errors.invalidCredentials' : 'errors.invalidUsername');
      return;
    }
    setError(null);
    setIsLoading(true);
    try {
      await (isLogin ? login : register)(name, password);
    } catch (err) {
      setError(accountErrorKey(err));
      setIsLoading(false);
    }
  };

  return (
    <Card className="border-0 shadow-xl">
      <form onSubmit={handleSubmit}>
        <CardContent className="space-y-4 pt-6">
          <Input
            placeholder={t('auth.username')}
            aria-label={t('auth.username')}
            autoComplete="username"
            value={username}
            onChange={e => setUsername(e.target.value)}
            disabled={isLoading}
            required
          />
          <Input
            type="password"
            placeholder={t('auth.password')}
            aria-label={t('auth.password')}
            autoComplete={isLogin ? 'current-password' : 'new-password'}
            value={password}
            onChange={e => setPassword(e.target.value)}
            disabled={isLoading}
            required
          />
          {error && (
            <motion.p
              role="alert"
              initial={{ opacity: 0, y: -10 }}
              animate={{ opacity: 1, y: 0 }}
              className="text-sm text-destructive text-center"
            >
              {t(error)}
            </motion.p>
          )}
        </CardContent>
        <CardFooter>
          <Button type="submit" className="w-full" disabled={isLoading}>
            {isLoading ? t('common.loading') : t(isLogin ? 'auth.loginButton' : 'auth.registerButton')}
          </Button>
        </CardFooter>
      </form>
    </Card>
  );
};
