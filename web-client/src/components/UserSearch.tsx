import { Search } from 'lucide-react';
import { Avatar } from '@/components/ui/avatar';
import { Input } from '@/components/ui/input';
import type { useUserSearch } from '@/hooks/useUserSearch';
import { useLanguage } from '@/i18n/LanguageContext';
import { getServerUrl } from '@/lib/utils';
import type { UserSummary } from '@/types';

interface UserSearchProps {
  search: ReturnType<typeof useUserSearch>;
  onSelect: (user: UserSummary) => void;
  placeholder?: string;
  autoFocus?: boolean;
  /** Extra mark at the right side of a found user. */
  renderMark?: (user: UserSummary) => React.ReactNode;
}

export const UserSearch = ({ search, onSelect, placeholder, autoFocus, renderMark }: UserSearchProps) => {
  const { t } = useLanguage();
  const { query, setQuery, results, isSearching } = search;

  return (
    <div className="space-y-2">
      <div className="relative">
        <Search className="absolute left-3 top-1/2 -translate-y-1/2 h-4 w-4 text-muted-foreground" />
        <Input
          className="pl-9"
          placeholder={placeholder ?? t('chat.searchPlaceholder')}
          value={query}
          onChange={e => setQuery(e.target.value)}
          autoFocus={autoFocus}
        />
      </div>
      {isSearching && <p className="text-sm text-muted-foreground text-center py-2">{t('common.loading')}</p>}
      {results?.length === 0 && <p className="text-sm text-muted-foreground text-center py-2">{t('chat.noUsersFound')}</p>}
      {!!results?.length && (
        <div className="max-h-64 overflow-y-auto">
          {results.map(user => (
            <button
              key={user.id}
              type="button"
              className="w-full flex items-center gap-2 p-2 text-left hover:bg-accent rounded-md"
              onClick={() => onSelect(user)}
            >
              <Avatar src={getServerUrl(user.avatar_url)} name={user.username} className="w-8 h-8 text-sm" />
              <span className="flex-1 min-w-0">
                <span className="block truncate">{user.display_name || user.username}</span>
                <span className="block truncate text-xs text-muted-foreground">@{user.username}</span>
              </span>
              {renderMark?.(user)}
            </button>
          ))}
        </div>
      )}
    </div>
  );
};
