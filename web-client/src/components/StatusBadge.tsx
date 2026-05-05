import React from 'react';

type Status = 'online' | 'offline';

const statusColors: Record<Status, string> = {
  online: 'bg-green-500',
  offline: 'bg-gray-400'
};

export const StatusBadge: React.FC<{ status: Status }> = ({ status }) => {
  return (
    <span className={`inline-block w-3 h-3 rounded-full ${statusColors[status]}`} />
  );
};