import { ShieldCheck } from 'lucide-react';
import { Modal } from '@/components/ui/modal';
import { useLanguage } from '@/i18n/LanguageContext';

export const AboutDialog = ({ onClose }: { onClose: () => void }) => {
  const { t } = useLanguage();
  return (
    <Modal title={t('appName')} onClose={onClose}>
      <div className="text-center space-y-4">
        <div className="mx-auto w-20 h-20 bg-primary/10 rounded-full flex items-center justify-center text-primary">
          <ShieldCheck className="h-10 w-10" />
        </div>
        <p className="text-muted-foreground text-sm leading-relaxed">{t('about.description')}</p>
        <div className="bg-muted/50 p-4 rounded-lg text-sm text-left space-y-2 border border-border/50">
          <p className="font-semibold">{t('about.developer')}</p>
          <p className="text-muted-foreground text-xs">{t('about.version')}</p>
        </div>
      </div>
    </Modal>
  );
};
