/** The same rules as on the server: these characters have a meaning in the protocol. */
export function isValidUsername(username: string): boolean {
  // eslint-disable-next-line no-control-regex
  return /^[^\s:"%\x00-\x1f\x7f]+$/.test(username) && new TextEncoder().encode(username).length <= 63;
}
