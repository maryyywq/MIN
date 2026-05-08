import React from 'react';
import { motion, AnimatePresence } from 'framer-motion';
import { Card } from '@/components/ui/card';
import { Button } from '@/components/ui/button';
import { X, ShieldCheck } from 'lucide-react';
import { useLanguage } from '@/i18n/LanguageContext';

interface AboutDialogProps {
  isOpen: boolean;
  onClose: () => void;
}

export const AboutDialog: React.FC<AboutDialogProps> = ({ isOpen, onClose }) => {
  const { t } = useLanguage();

  return (
    <AnimatePresence>
      {isOpen && (
        <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50 p-4" onClick={onClose}>
          <motion.div 
            initial={{ opacity: 0, scale: 0.95, y: 10 }} 
            animate={{ opacity: 1, scale: 1, y: 0 }} 
            exit={{ opacity: 0, scale: 0.95, y: 10 }}
            className="w-full max-w-sm" 
            onClick={e => e.stopPropagation()}
          >
            <Card className="p-6 relative text-center shadow-2xl border-primary/20 border-2">
              <Button variant="ghost" size="icon" className="absolute right-2 top-2" onClick={onClose}>
                <X className="h-4 w-4" />
              </Button>
              
              <div className="mx-auto w-20 h-20 bg-primary/10 rounded-full flex items-center justify-center mb-4 text-primary">
                <ShieldCheck className="h-10 w-10" />
              </div>
              
              <h2 className="text-3xl font-bold mb-2 tracking-tight text-primary">MIN</h2>
              
              <p className="text-muted-foreground text-sm mb-6 leading-relaxed">
                {t('about.description')}
              </p>
              
              <div className="bg-muted/50 p-4 rounded-lg text-sm text-left space-y-2 border border-border/50">
                <p className="font-semibold">{t('about.developer')}</p>
                <p className="text-muted-foreground text-xs">{t('about.version')}</p>
              </div>
            </Card>
          </motion.div>
        </div>
      )}
    </AnimatePresence>
  );
};