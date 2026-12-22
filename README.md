# MIN Messenger

English | [Русский](README.ru.md)

**MIN** is an end-to-end encrypted messenger: a multi-threaded server in C, a React client, and a custom text protocol over secure WebSockets between them.

![A private chat](docs/chat-light.png)

<details>
<summary>A group chat, dark theme</summary>

![A group chat](docs/group-dark.png)

</details>

## Key Features

- **End-to-end encryption** of messages and files with `libsodium`. The server stores only ciphertext.
- **Protection from key substitution:** the client remembers the keys of contacts, stops sending when a key changes, and shows a safety number to compare.
- **Group keys that rotate** when a member leaves, is removed or changes their key.
- **Several devices:** a recovery key moves the account's key to another browser.
- **Encrypted files and images** up to 10 MB.
- **Replies, reactions, editing and deletion** that appear at once, and automatic reconnection.
- **Light and dark themes**, and five languages: English, Russian, Belarusian, Kazakh and French.

## Tech Stack

| | |
| :--- | :--- |
| **Server** | C, POSIX threads, `libwebsockets`, `libpq`, `libsodium` (session tokens, Base64), bcrypt through `crypt_r` (passwords) |
| **Database** | PostgreSQL, parameterized queries only |
| **Client** | React, TypeScript, Vite, Tailwind CSS, Framer Motion, `libsodium-wrappers` |
| **Checks** | C test suite, Vitest, ESLint, strict TypeScript |

## How It Works

```mermaid
flowchart LR
    A[React client A] <-->|WSS: commands and ciphertext| S
    B[React client B] <-->|WSS| S
    T[TCP client, localhost only] <--> S
    S[C server] <--> P[(PostgreSQL)]
```

The server has two front ends that share one table of commands (`server/src/protocol.c`). One thread serves all WebSocket clients; a thread pool serves plain TCP clients. TCP has no TLS, so by default it listens on the loopback interface only.

## Encryption

### Private messages
The browser generates an X25519 key pair at registration and sends only the public key to the server. Messages are encrypted with `crypto_box`. It derives the same shared key on both sides, so the sender can read their own messages too.

### Groups
Messages are encrypted with one symmetric key per group (`crypto_secretbox`). An admin seals that key for each member with the member's public key (`crypto_box_seal`). Keys have versions: when the set of members or their keys changes, the server marks the key as stale, and the client of an admin creates the next version. Old versions are kept to read old messages.

### Files
Each file gets its own random key. The name, type, size and key of the file are encrypted as an ordinary message:

```text
[E2E_META:<encrypted metadata>]<encrypted file>
```

### Key storage
The private key is kept in IndexedDB, encrypted with a non-extractable WebCrypto key. If an account is opened on a device without its key, the client asks for the recovery key and never replaces the account's key silently.

### What this does not protect from
- **Metadata.** The server sees who writes to whom and when, message sizes, reactions, usernames, group names and avatars. Avatars are available to anyone who knows the URL.
- **The first contact.** The first key received for a contact is trusted. Compare safety numbers to rule out substitution.
- **A stolen private key.** There is no forward secrecy as in Signal: whoever gets the key can read past messages.
- **A malicious web page.** The server that hosts the client could serve changed code.
- **New group members** receive the current group key, so they can read messages sent since its last rotation.

## Getting Started

### With Docker

```bash
docker compose up --build
```

Then open https://localhost:8443 and accept the self-signed certificate. This setup is for local use: the database password is in the repository. `docker compose down --volumes` deletes all data.

### Without Docker

You need Linux or WSL with gcc, make, PostgreSQL, `libwebsockets-dev`, `libsodium-dev`, `libpq-dev` and Node.js 20.19+.

#### 1. Database

> `script.sql` deletes existing tables. To update a database created before sessions were added, run `server/sql/migrations/001_sessions_and_key_versions.sql` instead.

```bash
sudo -u postgres psql -c "CREATE USER admin WITH PASSWORD '123'"
sudo -u postgres psql -c "CREATE DATABASE messenger OWNER admin"
psql -h localhost -U admin -d messenger -f server/sql/script.sql
```

#### 2. Server

```bash
cd server
openssl req -x509 -newkey rsa:2048 -keyout key.pem -out cert.pem -days 365 -nodes -subj "/CN=localhost"
cp example.conf config.conf
make
./server
```

#### 3. Client

```bash
cd web-client
npm install
cp .env.example .env
npm run dev
```

The certificate is self-signed: open https://localhost:8081 once and accept it, then open https://localhost:5173.

## Testing

```bash
cd server && make test                      # uses the database from config.conf
cd web-client && npm run lint && npm test && npm run build
```

The server tests cover configuration, avatar validation, command framing, registration, sessions, group key rotation, database logic and access control. If the database is unavailable, its tests are marked `[SKIP]`. They create and delete users named `test_user_*`.

GitHub Actions runs all of this on every pull request, with the server tests under AddressSanitizer and UndefinedBehaviorSanitizer, and also starts the Docker setup.

## Protocol

Commands and replies are lines of text ending with `\n`. Arguments marked with `%` are percent-encoded (`encodeURIComponent`), so they may contain spaces and quotes. Only `REGISTER`, `LOGIN`, `RESUME` and `EXIT` work without signing in. `REF` is any positive number chosen by the client; the reply repeats it, which tells apart messages sent in a row. Failed commands are answered with `ERROR <text>` unless stated otherwise.

### Accounts and Sessions

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `REGISTER` | `<username> <password%> <pub_key>` | Creates an account. Replies `REGISTERED` or `AUTH_ERROR`. |
| `LOGIN` | `<username> <password%>` | Replies `AUTH_OK <user_id> <token> <username>` or `AUTH_ERROR`. |
| `RESUME` | `<token>` | Signs in by a session token (valid for 30 days). Same replies as `LOGIN`. |
| `LOGOUT` | *(none)* | Revokes the session token. Replies `LOGGED_OUT`. |
| `CHANGE_PASSWORD` | `<old%> <new%>` | Replies `PASSWORD_CHANGED` or `PASSWORD_ERROR`. Ends the user's other sessions. |
| `UPDATE_PROFILE` | `[DISPLAY_NAME "name%"] [AVATAR "data_url"]` | Changes the display name and/or the avatar (PNG, JPEG, GIF or WebP up to 1 MB). |
| `GET_PROFILE` | *(none)* | Returns the current user's profile. |
| `EXIT` | *(none)* | Closes the connection. |

### Private Messaging

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `SEND` | `<recipient> [REF n] [REPLY_TO id] <msg>` | Sends an encrypted message. Replies `SENT <msg_id> <ref>` or `SEND_FAILED <ref>`. |
| `HISTORY` | `<username>` | Returns the messages of a private chat. |

### Group Chats

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `CREATE_GROUP` | `<name%>` | Creates a group with the caller as its admin. Replies `GROUP_CREATED <group_id>`. |
| `UPDATE_GROUP` | `<group_id> [NAME "name%"] [AVATAR "data_url"]` | Changes the name or the avatar. Admins only. |
| `SEND_GROUP` | `<group_id> [REF n] [REPLY_TO id] <msg>` | Sends an encrypted message. Replies `GROUP_MESSAGE_SENT <msg_id> <ref>` or `SEND_FAILED <ref>`. |
| `GROUP_HISTORY` | `<group_id>` | Returns the messages of a group. |
| `ADD_GROUP_MEMBER` | `<group_id> <username> <key_version> <sealed_key>` | Adds a user together with the current group key sealed for them. Admins only. |
| `REMOVE_GROUP_MEMBER` | `<group_id> <username>` | Removes a user and marks the group key as stale. Admins only. |
| `LEAVE_GROUP` | `<group_id>` | Leaves the group. If no admin remains, the oldest member becomes one. |
| `GET_GROUP_MEMBERS` | `<group_id>` | Returns the members and their roles. |

### Message Actions and Data

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `EDIT_MESSAGE` | `<msg_id> <new_content>` | Edits the caller's own message. |
| `DELETE_MESSAGE` | `<msg_id>` | Erases the content of the caller's own message for everyone. |
| `REACT` | `<msg_id> <emoji>` | Adds the reaction or removes it if it exists. |
| `GET_CHATS` | *(none)* | Returns private and group chats in one list. |
| `SEARCH_USERS` | `<query%>` | Searches by username or display name. |

### E2EE Keys

| Command | Arguments | Description |
| :--- | :--- | :--- |
| `UPDATE_PUBLIC_KEY` | `<pub_key>` | Replaces the user's public key. Their old group keys are deleted and their groups marked for rotation. |
| `GET_PUBLIC_KEY` | `<username>` | Replies `PUBLIC_KEY <username> <key>`, or `NONE` instead of the key. |
| `GET_GROUP_KEYS` | `<group_id>` | Returns all versions of the group key sealed for the caller, and whether it must be rotated. |
| `ROTATE_GROUP_KEY` | `<group_id> <new_version> (<username> <sealed_key>)...` | Installs a new key, with exactly one sealed copy for every current member. Admins only. |

### Notifications from the Server

They carry only identifiers; the client then requests the data.

| Notification | Meaning |
| :--- | :--- |
| `NEW_MESSAGE <username>`, `GROUP_NEW_MESSAGE <group_id>` | A new message |
| `MESSAGE_UPDATED` | A message was edited, deleted or got a reaction |
| `NEW_CHAT` | The list of chats has changed |
| `GROUP_KEY_UPDATED <group_id>` | The group key was replaced or has to be |

## License

[MIT](LICENSE)
