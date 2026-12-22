import { motion } from 'framer-motion';
import { X } from 'lucide-react';
import { useEffect } from 'react';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from './button';
import { Card } from './card';

interface ModalProps {
  title: string;
  /** Without it the dialog cannot be dismissed. */
  onClose?: () => void;
  children: React.ReactNode;
}

export const Modal = ({ title, onClose, children }: ModalProps) => {
  const { t } = useLanguage();

  useEffect(() => {
    const handleKey = (e: KeyboardEvent) => { if (e.key === 'Escape') onClose?.(); };
    document.addEventListener('keydown', handleKey);
    return () => document.removeEventListener('keydown', handleKey);
  }, [onClose]);

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50 p-4" onClick={onClose}>
      <motion.div
        role="dialog"
        aria-modal="true"
        aria-label={title}
        initial={{ opacity: 0, scale: 0.95 }}
        animate={{ opacity: 1, scale: 1 }}
        className="w-full max-w-md max-h-[90vh] overflow-y-auto"
        onClick={e => e.stopPropagation()}
      >
        <Card className="p-6 space-y-4">
          <div className="flex items-center justify-between border-b pb-2">
            <h3 className="font-bold text-lg">{title}</h3>
            {onClose && (
              <Button variant="ghost" size="icon" onClick={onClose} aria-label={t('common.close')}><X className="h-4 w-4" /></Button>
            )}
          </div>
          {children}
        </Card>
      </motion.div>
    </div>
  );
};
