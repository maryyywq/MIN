import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import { parseServerMessage } from '@/utils/protocol';

export type MessageHandler = (payload: string) => void;

const MIN_RETRY_MS = 500;
const MAX_RETRY_MS = 15_000;
const REQUEST_TIMEOUT_MS = 10_000;

/** Keeps a WebSocket open, reconnecting with exponential backoff, and dispatches lines by status. */
export function useWebSocket(url: string) {
  const [isConnected, setIsConnected] = useState(false);
  const socketRef = useRef<WebSocket | null>(null);
  const handlersRef = useRef(new Map<string, Set<MessageHandler>>());

  useEffect(() => {
    let retryTimer: ReturnType<typeof setTimeout> | undefined;
    let retryDelay = MIN_RETRY_MS;
    let disposed = false;

    const connect = () => {
      const socket = new WebSocket(url);
      socketRef.current = socket;
      let buffer = '';

      socket.onopen = () => {
        retryDelay = MIN_RETRY_MS;
        setIsConnected(true);
      };
      socket.onclose = () => {
        if (disposed) return;
        setIsConnected(false);
        retryTimer = setTimeout(connect, retryDelay);
        retryDelay = Math.min(retryDelay * 2, MAX_RETRY_MS);
      };
      socket.onmessage = (event: MessageEvent<string>) => {
        const lines = (buffer + event.data).split('\n');
        buffer = lines.pop() ?? '';
        for (const line of lines) {
          const { status, payload } = parseServerMessage(line.trim());
          // Copy: a handler may unsubscribe itself while we iterate.
          [...(handlersRef.current.get(status) ?? [])].forEach(handler => handler(payload));
        }
      };
    };

    connect();
    return () => {
      disposed = true;
      clearTimeout(retryTimer);
      socketRef.current?.close();
    };
  }, [url]);

  /** Returns false if the command could not be sent because there is no connection. */
  const send = useCallback((command: string): boolean => {
    const socket = socketRef.current;
    if (socket?.readyState !== WebSocket.OPEN) return false;
    socket.send(command + '\n');
    return true;
  }, []);

  /** Subscribes to a status and returns the function that unsubscribes. */
  const on = useCallback((status: string, handler: MessageHandler) => {
    const handlers = handlersRef.current.get(status) ?? new Set();
    handlersRef.current.set(status, handlers.add(handler));
    return () => { handlers.delete(handler); };
  }, []);

  /** Sends a command and waits for one of the two statuses the server answers it with. */
  const request = useCallback((command: string, success: string, failure: string): Promise<string> =>
    new Promise((resolve, reject) => {
      const finish = (settle: () => void) => {
        offSuccess();
        offFailure();
        clearTimeout(timer);
        settle();
      };
      const offSuccess = on(success, payload => finish(() => resolve(payload)));
      const offFailure = on(failure, payload => finish(() => reject(new Error(payload))));
      const timer = setTimeout(() => finish(() => reject(new Error('Timeout'))), REQUEST_TIMEOUT_MS);
      if (!send(command)) finish(() => reject(new Error('Not connected')));
    }), [on, send]);

  return useMemo(() => ({ isConnected, send, on, request }), [isConnected, send, on, request]);
}
