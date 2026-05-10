# MIN Messenger

README is available in different languages:
* [en](https://github.com/maryyywq/MIN/blob/main/README.md)
* [ru](https://github.com/maryyywq/MIN/blob/main/README.ru.md)

**MIN** is a fast, privacy-first, zero-knowledge messenger.  
It uses a custom multi-threaded C backend and a React frontend, communicating via a custom WebSocket protocol.  
All messages and files are protected with end-to-end encryption (E2EE).

## Key Features

- **Zero-Knowledge Architecture:** the server acts only as a router and sees encrypted Base64 data only. Private keys never leave the client.
- **End-to-End Encryption:** powered by `libsodium`. Supports asymmetric encryption for direct messages and sealed symmetric encryption for group chats.
- **Encrypted File Sharing:** share images and documents up to 25 MB without exposing their content to the server.
- **Optimistic UI:** fast emoji reactions, message editing, and deletion without waiting for server round-trips.
- **Modern Frontend:** built with React, Tailwind CSS, and Framer Motion. Includes dark/light modes and smooth animations.
- **Internationalization:** available in English, Russian, Belarusian, Kazakh, and French.

## Tech Stack

### Backend
- **Language:** C (POSIX threads)
- **Networking:** `libwebsockets` (WSS), custom text-based protocol
- **Cryptography:** `libsodium` (Argon2/Bcrypt for password hashing)
- **Database:** PostgreSQL (`libpq` with parameterized queries)

### Frontend
- **Framework:** React + TypeScript + Vite
- **Styling:** Tailwind CSS + UI components
- **Cryptography:** `libsodium-wrappers` (X25519, XSalsa20Poly1305)

## How Encryption Works

MIN is designed so that no one, not even the database administrator, can read messages or view files.

### 1. Direct Messages (P2P Asymmetric)
When a user registers, their browser generates a public/private key pair.  
The public key is sent to the server.

When User A sends a message to User B, the client fetches User B’s public key, encrypts the message locally using authenticated encryption (`crypto_box`), and sends only the ciphertext.  
Only User B’s private key can decrypt it.

### 2. Group Chats (Sealed Symmetric)
Asymmetric encryption is too slow for large groups. When a group is created, the creator generates a random symmetric key.

For every invited member, the admin encrypts the group key using that member’s public key and stores it in the database (`group_keys` table).

Members download their sealed key, unseal it with their private key, and use the shared symmetric key to read and write group messages.

### 3. Encrypted File Sharing
Files are encrypted symmetrically in the browser. The resulting ciphertext is sent to the server.

The symmetric key and nonce needed to decrypt the file are packed into a metadata string, for example:

```text
[E2E_META:name|mime|size|nonce|key]
```

This metadata is then encrypted using the standard direct-message or group E2E method.
The server sees only random noise.

## Custom Protocol Commands

The client and server communicate via a custom newline-terminated (\n) text protocol over Secure WebSockets (WSS). Below is the complete API reference of all supported commands:

### Authentication & Profile
| Command | Arguments | Description |
| :--- | :--- | :--- |
| `REGISTER` | `<username> <password> <pub_key>` | Registers a new user and stores their E2E public key. |
| `LOGIN` | `<username> <password>` | Authenticates the user and initiates a session. |
| `UPDATE_PROFILE` | `[DISPLAY_NAME "name"] [AVATAR "b64"]` | Updates the current user's display name and/or avatar. |
| `GET_PROFILE` | *(none)* | Retrieves the current user's profile information. |
| `EXIT` | *(none)* | Closes the WebSocket connection. |

### Private Messaging
| Command | Arguments | Description |
| :--- | :--- | :--- |
| `SEND` | `<recipient> [REPLY_TO id] <msg>` | Sends a private E2E encrypted message to a user. |
| `HISTORY` | `<username>` | Retrieves the message history for a private chat. |

### Group Chats
| Command | Arguments | Description |
| :--- | :--- | :--- |
| `CREATE_GROUP` | `<group_name>` | Creates a new group and makes the creator an admin. |
| `UPDATE_GROUP` | `<group_id> [NAME "name"] [AVATAR "b64"]` | Updates the group's name or avatar. |
| `SEND_GROUP` | `<group_id> [REPLY_TO id] <msg>` | Sends a group E2E encrypted message. |
| `GROUP_HISTORY` | `<group_id>` | Retrieves the message history for a group chat. |
| `ADD_GROUP_MEMBER`| `<group_id> <username> <sealed_key>` | Invites a user and shares the E2E encrypted group key. |
| `REMOVE_GROUP_MEMBER` | `<group_id> <username>` | Removes a specific user from the group. |
| `LEAVE_GROUP` | `<group_id>` | The current user leaves the group. |
| `GET_GROUP_MEMBERS` | `<group_id>` | Retrieves the list of members in a group. |

### Message Actions & Data Retrieval
| Command | Arguments | Description |
| :--- | :--- | :--- |
| `EDIT_MESSAGE` | `<msg_id> <new_content>` | Edits an existing message (validates sender). |
| `DELETE_MESSAGE` | `<msg_id>` | Soft-deletes a message for all users in the chat. |
| `REACT` | `<msg_id> <emoji>` | Toggles an emoji reaction (adds if missing, removes if exists). |
| `GET_CHATS` | *(none)* | Retrieves the unified list of private and group chats. |
| `SEARCH_USERS` | `<query>` | Searches for users by username or display name. |

### E2EE Key Management
| Command | Arguments | Description |
| :--- | :--- | :--- |
| `UPDATE_PUBLIC_KEY` | `<pub_key>` | Updates the user's asymmetric E2E public key. |
| `GET_PUBLIC_KEY` | `<username>` | Retrieves the E2E public key of a specific user. |
| `GET_GROUP_KEYS` | `<group_id>` | Retrieves all sealed symmetric keys for members of a group. |

## Getting Started
Prerequisites

You need a Linux environment (or WSL) with the following installed:

- gcc
- make
- PostgreSQL
- libwebsockets-dev
- libsodium-dev
- libpq-dev
- Node.js v18+

### 1. Database Setup

Log into PostgreSQL and create the database:

```
sudo -u postgres psql
CREATE DATABASE messenger;
CREATE USER admin WITH ENCRYPTED PASSWORD '123';
GRANT ALL PRIVILEGES ON DATABASE messenger TO admin;
\q
```

Import the schema:

```
psql -U admin -d messenger -f script.sql
```

### 2. Backend Setup

Navigate to the server directory and generate a self-signed SSL certificate for the WSS connection:

```
openssl req -x509 -newkey rsa:2048 -keyout key.pem -out cert.pem -days 365 -nodes -subj "/CN=localhost"
```

Configure config.conf in the server directory:
```
port = 8080
ws_port = 8081
thread_pool_size = 10
max_clients = 100
db_conninfo = dbname=postgres user=admin password=123 host=localhost
log_file = server.log
```

Build and run the server:
```
make
./server
```

### 3. Frontend Setup

Navigate to the client directory and create a .env file:

```
VITE_WS_URL=wss://localhost:8081
VITE_API_URL=https://localhost:8081
```

Install dependencies and start the Vite development server:
```
npm install
npm run dev
```

## Testing

The C backend includes an automated test suite covering:

- configuration parsing
- Base64 decoding
- TCP socket initialization
- thread pool synchronization
- protocol parsing robustness
- database business logic
- registration
- E2E key management
- private messaging
- group messaging
- reactions
- cascade deletion

To run the test suite, go to the server directory and execute:
```
make test
```
Expected output:
```
Starting Comprehensive Test Suite for Messenger Server

[OK] Config Parser (Valid File)
[OK] Config Parser (Fallback Defaults)
[OK] Config Parser (Missing File Handling)
[OK] Base64 Decoder (All Padding Variations)
[OK] File Logger
[OK] TCP Socket Initialization
[OK] Thread Pool Initialization and Destruction
[OK] Protocol Parser Robustness
[OK] Comprehensive Database Logic (Auth, P2P, Groups, E2E Keys, Reactions)

All tests completed successfully!
```
