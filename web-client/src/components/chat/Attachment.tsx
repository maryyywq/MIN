import { FileIcon, Loader2 } from 'lucide-react';
import { useEffect, useState } from 'react';
import { useLanguage } from '@/i18n/LanguageContext';
import type { FileContent } from '@/services/messageFormat';
import { decryptToBlob } from './files';

interface AttachmentProps {
  file: FileContent;
  onDownload: () => void;
}

const ImageAttachment = ({ file, onDownload }: AttachmentProps) => {
  const { t } = useLanguage();
  const [src, setSrc] = useState<string | null>(null);
  const [hasFailed, setHasFailed] = useState(false);

  useEffect(() => {
    let url: string | undefined;
    // Decryption blocks the thread, so let the chat appear first.
    const timer = setTimeout(() => {
      try {
        url = URL.createObjectURL(decryptToBlob(file));
        setSrc(url);
      } catch {
        setHasFailed(true);
      }
    });
    return () => {
      clearTimeout(timer);
      if (url) URL.revokeObjectURL(url);
    };
  }, [file]);

  if (hasFailed) {
    return <p className="text-xs border border-current p-2 rounded">{t('errors.fileDecryptionFailed')}</p>;
  }
  if (!src) {
    return (
      <div className="w-[200px] h-[150px] bg-black/10 dark:bg-white/10 animate-pulse flex items-center justify-center rounded">
        <Loader2 className="h-6 w-6 animate-spin" />
      </div>
    );
  }
  return (
    <button type="button" onClick={onDownload} title={t('chat.saveImage')}>
      <img src={src} alt={file.name} className="max-w-[250px] max-h-[250px] object-cover rounded border border-border/50 hover:opacity-90 transition-opacity" />
    </button>
  );
};

export const Attachment = ({ file, onDownload }: AttachmentProps) => {
  const { t } = useLanguage();
  if (file.mime.startsWith('image/')) return <ImageAttachment file={file} onDownload={onDownload} />;
  return (
    <button
      type="button"
      className="flex items-center gap-3 p-3 text-left bg-black/5 dark:bg-white/5 rounded hover:bg-black/10 dark:hover:bg-white/10 transition-colors border border-border/50"
      onClick={onDownload}
      title={t('chat.downloadFile')}
    >
      <span className="bg-primary/20 text-primary p-2 rounded-full"><FileIcon className="h-5 w-5" /></span>
      <span className="overflow-hidden">
        <span className="block font-medium text-sm truncate max-w-[200px]">{file.name}</span>
        <span className="block text-xs opacity-70 mt-0.5">{(file.size / (1024 * 1024)).toFixed(2)} MB</span>
      </span>
    </button>
  );
};
