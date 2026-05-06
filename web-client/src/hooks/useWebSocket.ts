import { useEffect, useRef, useState } from 'react';
import { parseServerMessage } from '../utils/parser';

type MessageHandler = (payload: string, multiline?: string) => void;

export function useWebSocket(url: string) {
  const [isConnected, setIsConnected] = useState(false);
  const wsRef = useRef<WebSocket | null>(null);
  const handlersRef = useRef<Map<string, MessageHandler>>(new Map());
  const queueRef = useRef<string[]>([]);
  const bufferRef = useRef<string>('');

  useEffect(() => {
    const ws = new WebSocket(url);
    wsRef.current = ws;

    ws.onopen = () => {
      setIsConnected(true);
      queueRef.current.forEach(msg => ws.send(msg + '\n'));
      queueRef.current = [];
    };

    ws.onclose = () => setIsConnected(false);
    ws.onerror = (err) => console.error('WebSocket error', err);

    ws.onmessage = (event) => {
      bufferRef.current += event.data;
      const lines = bufferRef.current.split('\n');
      bufferRef.current = lines.pop() || '';

      for (const line of lines) {
        if (line.trim().length === 0) continue;
        const parsed = parseServerMessage(line);
        console.log('📨 Received:', parsed.status, parsed.payload?.substring(0, 50), parsed.multiline?.substring(0, 50));
        const handler = handlersRef.current.get(parsed.status);
        if (handler) {
          handler(parsed.payload, parsed.multiline);
        } else {
          console.log('Unhandled message:', parsed);
        }
      }
    };

    return () => ws.close();
  }, [url]);

  const send = (message: string) => {
    if (wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(message + '\n');
    } else {
      queueRef.current.push(message);
    }
  };

  const addHandler = (status: string, handler: MessageHandler) => {
    console.log('Registering handler for status:', status);
    handlersRef.current.set(status, handler);
  };

  const removeHandler = (status: string) => {
    handlersRef.current.delete(status);
  };

  return { isConnected, send, addHandler, removeHandler };
}