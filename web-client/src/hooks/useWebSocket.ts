import { useEffect, useRef, useState } from 'react';
import { parseServerMessage } from '../utils/parser';

export type MessageHandler = (payload: string, multiline?: string) => void;

export function useWebSocket(url: string) {
  const [isConnected, setIsConnected] = useState(false);
  const wsRef = useRef<WebSocket | null>(null);
  // Используем Set, чтобы хранить НЕСКОЛЬКО обработчиков для одного статуса
  const handlersRef = useRef<Map<string, Set<MessageHandler>>>(new Map());
  const bufferRef = useRef<string>(''); 

  useEffect(() => {
    const ws = new WebSocket(url);
    wsRef.current = ws;

    ws.onopen = () => {
      console.log('✅ WebSocket Connected');
      setIsConnected(true);
      bufferRef.current = ''; 
    };

    ws.onclose = () => setIsConnected(false);
    ws.onerror = (err) => console.error('WebSocket error', err);

    ws.onmessage = (event) => {
      bufferRef.current += event.data;
      let lines = bufferRef.current.split('\n');
      bufferRef.current = lines.pop() || '';

      for (const line of lines) {
        const trimmed = line.trim();
        if (!trimmed) continue;

        console.log('📨 Received Line:', trimmed);
        const parsed = parseServerMessage(trimmed);
        
        const handlers = handlersRef.current.get(parsed.status);
        if (handlers) {
          // Вызываем ВСЕ зарегистрированные функции для этого статуса
          handlers.forEach(handler => handler(parsed.payload, parsed.multiline));
        }
      }
    };

    return () => ws.close();
  }, [url]);

  const send = (message: string) => {
    if (wsRef.current?.readyState === WebSocket.OPEN) {
      wsRef.current.send(message + '\n');
    }
  };

  const addHandler = (status: string, handler: MessageHandler) => {
    if (!handlersRef.current.has(status)) {
      handlersRef.current.set(status, new Set());
    }
    handlersRef.current.get(status)!.add(handler);
  };

  const removeHandler = (status: string, handler?: MessageHandler) => {
    const handlers = handlersRef.current.get(status);
    if (!handlers) return;
    
    if (handler) {
      handlers.delete(handler);
      if (handlers.size === 0) {
        handlersRef.current.delete(status);
      }
    } else {
      handlersRef.current.delete(status); // Очистка всего (если не указали конкретный)
    }
  };

  return { isConnected, send, addHandler, removeHandler };
}