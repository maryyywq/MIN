import React, { useState } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import { useLanguage } from '@/i18n/LanguageContext';
import { Button } from '@/components/ui/button';
import { Input } from '@/components/ui/input';
import { Card } from '@/components/ui/card';
import { motion } from 'framer-motion';
import { X, Camera } from 'lucide-react';
import toast from 'react-hot-toast';

interface GroupSettingsProps {
  isOpen: boolean;
  onClose: () => void;
  groupId: number;
  groupName: string;
}

export const GroupSettingsDialog: React.FC<GroupSettingsProps> = ({ isOpen, onClose, groupId, groupName }) => {
  const [name, setName] = useState(groupName);
  const [avatar, setAvatar] = useState<string | null>(null);
  const { send } = useSocket();
  const { t } = useLanguage();

  const handleSave = () => {
    if (!name.trim()) return;
    send(`UPDATE_GROUP ${groupId} NAME "${name}" ${avatar ? `AVATAR "${avatar}"` : ""}`);
    toast.success(t('profile.updateSuccess'));
    send('GET_CHATS');
    onClose();
  };

  const handleFileChange = (e: React.ChangeEvent<HTMLInputElement>) => {
    const file = e.target.files?.[0];
    if (!file) return;
    const reader = new FileReader();
    reader.onloadend = () => {
      setAvatar(reader.result as string);
    };
    reader.readAsDataURL(file);
  };

  if (!isOpen) return null;

  return (
    <div className="fixed inset-0 z-50 flex items-center justify-center bg-black/50 p-4">
      <motion.div initial={{ opacity: 0, scale: 0.95 }} animate={{ opacity: 1, scale: 1 }} className="w-full max-w-md">
        <Card className="p-6 space-y-4">
          <div className="flex justify-between items-center border-b pb-2">
            <h3 className="text-lg font-bold">{t('chat.editGroup')}</h3>
            <Button variant="ghost" size="icon" onClick={onClose}><X /></Button>
          </div>

          <div className="flex flex-col items-center gap-3">
            <div className="relative w-24 h-24 rounded-full bg-primary/10 overflow-hidden border-2 border-primary/20">
              {avatar ? <img src={avatar} className="w-full h-full object-cover" /> : <div className="w-full h-full flex items-center justify-center text-3xl font-bold text-primary">{name[0]}</div>}
              <label className="absolute inset-0 flex items-center justify-center bg-black/40 opacity-0 hover:opacity-100 cursor-pointer transition-opacity">
                <Camera className="text-white" />
                <input type="file" className="hidden" accept="image/*" onChange={handleFileChange} />
              </label>
            </div>
          </div>

          <div className="space-y-2">
            <label className="text-sm font-medium">{t('chat.groupName')}</label>
            <Input value={name} onChange={(e) => setName(e.target.value)} />
          </div>

          <div className="pt-4 flex gap-2">
            <Button className="flex-1" onClick={handleSave}>{t('chat.save')}</Button>
            <Button className="flex-1" variant="outline" onClick={onClose}>{t('common.cancel')}</Button>
          </div>
        </Card>
      </motion.div>
    </div>
  );
};