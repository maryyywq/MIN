export interface ServerMessage {
  status: string;
  payload: string;
}

/** Splits a server line "STATUS payload" into its parts. */
export function parseServerMessage(line: string): ServerMessage {
  const space = line.indexOf(' ');
  if (space === -1) return { status: line, payload: '' };
  return { status: line.slice(0, space), payload: line.slice(space + 1).trim() };
}

/** Text arguments are percent-encoded, so they may contain spaces and quotes. */
export const encodeArg = (text: string) => encodeURIComponent(text);

/** Parses a JSON payload from the server; returns null if it is malformed. */
export function parseJson<T>(payload: string): T | null {
  try {
    return JSON.parse(payload) as T;
  } catch {
    console.error('Malformed JSON from the server');
    return null;
  }
}
