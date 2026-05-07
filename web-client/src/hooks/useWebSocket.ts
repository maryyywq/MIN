import { useEffect, useRef, useState } from 'react';
import { parseServerMessage } from '../utils/parser';

type MessageHandler = (payload: string, multiline?: string) => void;

export function useWebSocket(url: string) {
  const [isConnected, setIsConnected] = useState(false);
  const wsRef = useRef<WebSocket | null>(null);
  const handlersRef = useRef<Map<string, MessageHandler>>(new Map());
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
      // Накапливаем данные
      bufferRef.current += event.data;
      
      // Ищем концы строк
      let lines = bufferRef.current.split('\n');
      
      // Оставляем последний (неполный) кусок в буфере
      bufferRef.current = lines.pop() || '';

      for (const line of lines) {
        const trimmed = line.trim();
        if (!trimmed) continue;

        console.log('📨 Received Line:', trimmed);
        const parsed = parseServerMessage(trimmed);
        const handler = handlersRef.current.get(parsed.status);
        
        if (handler) {
          handler(parsed.payload, parsed.multiline);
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
    handlersRef.current.set(status, handler);
  };

  const removeHandler = (status: string) => {
    handlersRef.current.delete(status);
  };

  return { isConnected, send, addHandler, removeHandler };
}