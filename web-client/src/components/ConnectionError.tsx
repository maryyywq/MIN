import React from 'react';
import { motion } from 'framer-motion';
import { WifiOff } from 'lucide-react';
import { useLanguage } from '@/i18n/LanguageContext';

export const ConnectionError: React.FC = () => {
  const { t } = useLanguage();

  return (
    <div className="min-h-screen flex items-center justify-center bg-gradient-to-br from-primary/5 via-background to-secondary/5 p-4">
      <motion.div
        initial={{ opacity: 0, scale: 0.9 }}
        animate={{ opacity: 1, scale: 1 }}
        transition={{ duration: 0.5 }}
        className="text-center"
      >
        <motion.div
          animate={{ rotate: 360 }}
          transition={{ repeat: Infinity, duration: 2, ease: "linear" }}
          className="inline-block mb-4"
        >
          <WifiOff className="h-16 w-16 text-muted-foreground" />
        </motion.div>
        <h2 className="text-2xl font-semibold mb-2">{t('errors.connectionError')}</h2>
        <p className="text-muted-foreground">{t('errors.tryAgainLater')}</p>
      </motion.div>
    </div>
  );
};