import React, { useState } from 'react';
import { useAuth } from '@/contexts/AuthContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card, CardContent, CardFooter } from '@/components/ui/card';
import { motion } from 'framer-motion';
import toast from 'react-hot-toast';

export const LoginForm: React.FC = () => {
  const [username, setUsername] = useState('');
  const [password, setPassword] = useState('');
  const [loading, setLoading] = useState(false);
  const { login, error, clearError } = useAuth();
  const { t } = useLanguage();

  const handleSubmit = async (e: React.FormEvent) => {
    e.preventDefault();
    if (!username.trim() || !password.trim()) {
      toast.error(t('errors.requiredField'));
      return;
    }
    clearError();
    setLoading(true);
    try {
      await login(username, password);
    } catch (err) {
      // ошибка уже отображается через error
    } finally {
      setLoading(false);
    }
  };

  // Определяем локализованный текст ошибки
  const getLocalizedError = () => {
    if (!error) return null;
    if (error.includes('Invalid credentials') || error.includes('Неверные')) {
      return t('errors.invalidCredentials');
    }
    if (error.includes('already exists') || error.includes('уже существует')) {
      return t('errors.userExists');
    }
    return error;
  };

  const localizedError = getLocalizedError();

  return (
    <motion.div
      initial={{ opacity: 0, scale: 0.95 }}
      animate={{ opacity: 1, scale: 1 }}
      transition={{ duration: 0.3 }}
    >
      <Card className="border-0 shadow-xl">
        <form onSubmit={handleSubmit}>
          <CardContent className="space-y-4 pt-6">
            <Input
              type="text"
              placeholder={t('auth.username')}
              value={username}
              onChange={(e) => setUsername(e.target.value)}
              disabled={loading}
              required
            />
            <Input
              type="password"
              placeholder={t('auth.password')}
              value={password}
              onChange={(e) => setPassword(e.target.value)}
              disabled={loading}
              required
            />
            {localizedError && (
              <motion.p
                initial={{ opacity: 0, y: -10 }}
                animate={{ opacity: 1, y: 0 }}
                className="text-sm text-destructive text-center"
              >
                {localizedError}
              </motion.p>
            )}
          </CardContent>
          <CardFooter>
            <Button type="submit" className="w-full" disabled={loading}>
              {loading ? '...' : t('auth.loginButton')}
            </Button>
          </CardFooter>
        </form>
      </Card>
    </motion.div>
  );
};