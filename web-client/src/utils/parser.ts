export interface ServerResponse {
  status: string;
  payload: string;
  multiline?: string;
}

export function parseServerMessage(raw: string): ServerResponse {
  const line = raw.trim();
  if (!line) return { status: '', payload: '', multiline: undefined };

  // Если строка начинается с '{' или '[', это JSON
  if (line.startsWith('{') || line.startsWith('[')) {
    return { status: 'JSON', payload: '', multiline: line };
  }

  const spaceIndex = line.indexOf(' ');
  if (spaceIndex === -1) {
    // Статус без дополнительного текста (например, "WELCOME")
    return { status: line, payload: '', multiline: undefined };
  }

  const status = line.slice(0, spaceIndex);
  const rest = line.slice(spaceIndex + 1).trim();
  
  // Если остаток начинается с '{' или '[', считаем его multiline JSON
  if (rest.startsWith('{') || rest.startsWith('[')) {
    return { status, payload: '', multiline: rest };
  }
  
  return { status, payload: rest, multiline: undefined };
}