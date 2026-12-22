-- Secure Messenger Database Schema (PostgreSQL)
-- Version: 1.0
-- Architecture: Zero-Knowledge Server (End-to-End Encryption supported)

-- Clean up existing tables to ensure a fresh start
DROP TABLE IF EXISTS sessions CASCADE;
DROP TABLE IF EXISTS group_keys CASCADE;
DROP TABLE IF EXISTS user_keys CASCADE;
DROP TABLE IF EXISTS reactions CASCADE;
DROP TABLE IF EXISTS messages CASCADE;
DROP TABLE IF EXISTS group_members CASCADE;
DROP TABLE IF EXISTS group_chats CASCADE;
DROP TABLE IF EXISTS private_chats CASCADE;
DROP TABLE IF EXISTS audit_log CASCADE;
DROP TABLE IF EXISTS users CASCADE;

-- 1. USERS
-- Stores core user accounts. Passwords are hashed. No plain-text data is exposed.
CREATE TABLE users (
    id            SERIAL PRIMARY KEY,
    username      TEXT NOT NULL UNIQUE,
    password_hash CHAR(60) NOT NULL,       -- Bcrypt/Argon2 salted hash
    display_name  TEXT,                    -- Optional visible name
    created_at    TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    last_seen     TIMESTAMPTZ,             -- Updated periodically or on disconnect
    avatar_url    TEXT,                    -- URL to profile picture (public, unencrypted)
    status        TEXT DEFAULT 'offline' CHECK (status IN ('online', 'offline'))
);

COMMENT ON TABLE users IS 'Core user accounts table';
COMMENT ON COLUMN users.password_hash IS 'Salted hash of the user password';
COMMENT ON COLUMN users.avatar_url IS 'Path to user avatar image on the server';

-- 1.1. SESSIONS
-- Login tokens. The client keeps the token, the server only its hash.
CREATE TABLE sessions (
    token_hash TEXT PRIMARY KEY,           -- BLAKE2b hash of the token, hex
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at TIMESTAMPTZ NOT NULL DEFAULT CURRENT_TIMESTAMP,
    expires_at TIMESTAMPTZ NOT NULL
);

COMMENT ON TABLE sessions IS 'Active login sessions';

CREATE INDEX idx_sessions_user ON sessions(user_id);

-- 2. PRIVATE CHATS (Peer-to-Peer)
-- Represents a direct chat between exactly two users
CREATE TABLE private_chats (
    id         SERIAL PRIMARY KEY,
    user1_id   INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    user2_id   INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    
    -- Constraint to ensure (user1, user2) pair is strictly unique.
    -- We enforce user1_id < user2_id so the DB doesn't treat (1,2) and (2,1) as different chats.
    CONSTRAINT private_chats_unique_pair UNIQUE (user1_id, user2_id),
    CONSTRAINT private_chats_order CHECK (user1_id < user2_id)
);

COMMENT ON TABLE private_chats IS 'Direct messaging rooms between two users';

-- The UNIQUE constraint already covers lookups by user1_id; this one covers user2_id.
CREATE INDEX idx_private_chats_user2 ON private_chats(user2_id);


-- 3. GROUP CHATS
-- Represents a multi-user chat room.
CREATE TABLE group_chats (
    id          SERIAL PRIMARY KEY,
    name        TEXT NOT NULL,                                           -- Group Name
    owner_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE, -- Creator/Admin
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    description TEXT,
    avatar_url  TEXT,                                                    -- Path to group avatar
    key_version INTEGER NOT NULL DEFAULT 0,                              -- Current E2EE key version, 0 = no key yet
    key_stale   BOOLEAN NOT NULL DEFAULT FALSE                           -- Members changed: an admin must rotate the key
);

COMMENT ON TABLE group_chats IS 'Multi-user chat rooms';


-- 4. GROUP MEMBERS
-- Junction table linking users to group chats.
CREATE TABLE group_members (
    group_id   INTEGER NOT NULL REFERENCES group_chats(id) ON DELETE CASCADE,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    role       TEXT NOT NULL DEFAULT 'member' CHECK (role IN ('admin', 'member')),
    joined_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (group_id, user_id)
);

COMMENT ON TABLE group_members IS 'Tracks which users belong to which groups';

CREATE INDEX idx_group_members_user ON group_members(user_id);


-- 5. MESSAGES
-- Universal table for both Private and Group messages.
-- NOTE: Due to E2E Encryption, the 'content' field stores Base64-encoded ciphertext.
CREATE TABLE messages (
    id                SERIAL PRIMARY KEY,
    chat_type         TEXT NOT NULL CHECK (chat_type IN ('private', 'group')),
    chat_id           INTEGER NOT NULL, -- Refers to private_chats(id) OR group_chats(id)
    sender_id         INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    content           TEXT NOT NULL,    -- Encrypted payload (Text or [E2E_META] for files)
    sent_at           TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    edited_at         TIMESTAMPTZ,      -- NULL if never edited
    deleted           BOOLEAN DEFAULT FALSE, -- Soft-delete flag
    reply_to_id       INTEGER REFERENCES messages(id) ON DELETE SET NULL -- For quoted messages
);

COMMENT ON TABLE messages IS 'Stores all messages. Content is E2E encrypted, server cannot read it.';
COMMENT ON COLUMN messages.content IS 'Base64 E2E encrypted string. Also handles files via [E2E_META] tags.';
COMMENT ON COLUMN messages.deleted IS 'Soft-delete flag (hides message but keeps the row)';

-- Indexes for extremely fast message history retrieval
CREATE INDEX idx_messages_chat ON messages(chat_type, chat_id, sent_at DESC);
CREATE INDEX idx_messages_sender ON messages(sender_id, sent_at);


-- 6. REACTIONS
-- Stores emoji reactions to specific messages.
CREATE TABLE reactions (
    id          SERIAL PRIMARY KEY,
    message_id  INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    emoji       TEXT NOT NULL, -- Unicode emoji string (e.g., '👍', '❤️')
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    UNIQUE (message_id, user_id, emoji) -- A user can leave a specific emoji only once
);

COMMENT ON TABLE reactions IS 'User emoji reactions attached to messages';

CREATE INDEX idx_reactions_message ON reactions(message_id);


-- 7. END-TO-END ENCRYPTION (E2EE) KEYS
-- Required for Zero-Knowledge architecture.

-- 7.1. User Public Keys (Asymmetric Encryption)
-- Each user generates a KeyPair locally. The Public Key is uploaded here so 
-- other users can encrypt messages meant for them.
CREATE TABLE user_keys (
    user_id    INTEGER PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
    public_key TEXT NOT NULL, -- Base64 encoded LibSodium public key (crypto_box)
    created_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    updated_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

COMMENT ON TABLE user_keys IS 'Stores public keys for users to enable P2P asymmetric encryption';

-- 7.2. Group Keys (Symmetric Encryption encrypted via Asymmetric)
-- Group chats use a single symmetric key. When a user is added, the group key 
-- is encrypted with that user's Public Key and stored here.
CREATE TABLE group_keys (
    group_id      INTEGER NOT NULL REFERENCES group_chats(id) ON DELETE CASCADE,
    user_id       INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    encrypted_key TEXT NOT NULL, -- Base64 encoded symmetric group key, sealed for this specific user
    key_version   INTEGER NOT NULL, -- Old versions are kept so that members can still read old messages
    PRIMARY KEY (group_id, user_id, key_version)
);

COMMENT ON TABLE group_keys IS 'Stores every version of the group symmetric key, encrypted for each member';


-- 8. AUDIT LOG
-- Tracks important server events for security and debugging purposes.
CREATE TABLE audit_log (
    id          SERIAL PRIMARY KEY,
    event_type  TEXT NOT NULL, -- e.g., 'user_login', 'login_failed', 'password_changed'
    user_id     INTEGER REFERENCES users(id) ON DELETE SET NULL,
    details     TEXT,          -- Additional text context
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

COMMENT ON TABLE audit_log IS 'Security and action logs tracking system usage';

CREATE INDEX idx_audit_log_user_time ON audit_log(user_id, created_at DESC);
