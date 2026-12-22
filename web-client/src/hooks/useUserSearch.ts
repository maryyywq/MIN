import { useEffect, useState } from 'react';
import { useSocket } from '@/contexts/SocketContext';
import type { UserSummary } from '@/types';
import { encodeArg, parseJson } from '@/utils/protocol';

const MIN_QUERY_LENGTH = 2;
const DEBOUNCE_MS = 300;

/** Searches users as the query changes. results is null until there is an answer to show. */
export function useUserSearch() {
  const { send, on } = useSocket();
  const [query, setQuery] = useState('');
  const [found, setFound] = useState<UserSummary[] | null>(null);
  const term = query.trim();
  const isActive = term.length >= MIN_QUERY_LENGTH;

  useEffect(() => on('SEARCH_RESULT', payload => setFound(parseJson<UserSummary[]>(payload))), [on]);

  useEffect(() => {
    if (!isActive) return;
    const timer = setTimeout(() => send(`SEARCH_USERS ${encodeArg(term)}`), DEBOUNCE_MS);
    return () => clearTimeout(timer);
  }, [term, isActive, send]);

  const updateQuery = (next: string) => {
    setQuery(next);
    setFound(null);
  };

  return { query, setQuery: updateQuery, results: isActive ? found : null, isSearching: isActive && !found };
}
