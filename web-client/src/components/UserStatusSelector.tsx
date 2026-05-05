import React from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { Button } from '@/components/ui/button';
import { cn } from '@/lib/utils';
import { useLanguage } from '@/i18n/LanguageContext';

const statuses = [
  { value: 'online', labelKey: 'status.online', color: 'bg-green-500' },
  { value: 'away', labelKey: 'status.away', color: 'bg-yellow-500' },
  { value: 'busy', labelKey: 'status.busy', color: 'bg-red-500' },
  { value: 'offline', labelKey: 'status.offline', color: 'bg-gray-400' },
] as const;

export const UserStatusSelector: React.FC = () => {
  const { send } = useSocket();
  const { t } = useLanguage();

  return (
    <div className="flex gap-1 p-2 border-b">
      {statuses.map(({ value, labelKey, color }) => (
        <Button
          key={value}
          variant="ghost"
          size="sm"
          onClick={() => send(`STATUS ${value}`)}
          className="flex items-center gap-1"
        >
          <span className={cn("w-2 h-2 rounded-full", color)} />
          <span className="text-xs">{t(labelKey)}</span>
        </Button>
      ))}
    </div>
  );
};