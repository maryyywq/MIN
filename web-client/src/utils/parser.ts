export interface ServerResponse {
  status: string;
  payload: string;
  multiline?: string;
}

export function parseServerMessage(raw: string): ServerResponse {
  const trimmed = raw.trim();
  if (trimmed.startsWith('{') || trimmed.startsWith('[')) {
    return { status: 'JSON', payload: '', multiline: trimmed };
  }
  const spaceIndex = trimmed.indexOf(' ');
  if (spaceIndex === -1) {
    return { status: trimmed, payload: '', multiline: undefined };
  }
  const status = trimmed.slice(0, spaceIndex);
  const rest = trimmed.slice(spaceIndex + 1).trim();
  // Если оставшаяся часть начинается с '{' или '[', это JSON payload
  if (rest.startsWith('{') || rest.startsWith('[')) {
    return { status, payload: rest, multiline: undefined };
  }
  return { status, payload: rest, multiline: undefined };
}