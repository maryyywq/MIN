export interface ServerResponse {
  status: string;
  payload: string;
  multiline?: string;
}

export function parseServerMessage(raw: string): ServerResponse {
  const trimmed = raw.trim();
  // Если сообщение начинается с '{' или '[', считаем его JSON без статуса
  if (trimmed.startsWith('{') || trimmed.startsWith('[')) {
    return {
      status: 'JSON',
      payload: '',
      multiline: trimmed
    };
  }

  // Ищем первый пробел для разделения статуса и payload
  const spaceIndex = trimmed.indexOf(' ');
  if (spaceIndex === -1) {
    return {
      status: trimmed,
      payload: '',
      multiline: undefined
    };
  }

  const status = trimmed.slice(0, spaceIndex);
  const payload = trimmed.slice(spaceIndex + 1);
  // multiline отсутствует, так как все данные в одной строке
  return { status, payload, multiline: undefined };
}