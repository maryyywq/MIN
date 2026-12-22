import { useState } from 'react';
import { cn } from '@/lib/utils';

interface AvatarProps {
  src?: string;
  name: string;
  /** Size and font classes, such as "w-10 h-10 text-sm". */
  className?: string;
}

/** A round picture, or the first letter of the name if there is none or it fails to load. */
export const Avatar = ({ src, name, className }: AvatarProps) => {
  const [failedSrc, setFailedSrc] = useState<string>();
  return (
    <div className={cn('rounded-full bg-primary/10 text-primary font-medium flex items-center justify-center overflow-hidden shrink-0', className)}>
      {src && src !== failedSrc
        ? <img src={src} alt="" className="w-full h-full object-cover" onError={() => setFailedSrc(src)} />
        : <span>{[...name][0]?.toUpperCase() ?? '?'}</span>}
    </div>
  );
};
