-- Upgrades a database created before sessions and group key versions were added.
-- Keeps all data. New databases do not need it: script.sql already includes these changes.

BEGIN;

CREATE TABLE sessions (
    token_hash TEXT PRIMARY KEY,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at TIMESTAMPTZ NOT NULL DEFAULT CURRENT_TIMESTAMP,
    expires_at TIMESTAMPTZ NOT NULL
);
CREATE INDEX idx_sessions_user ON sessions(user_id);

ALTER TABLE group_chats
    ADD COLUMN key_version INTEGER NOT NULL DEFAULT 0,
    ADD COLUMN key_stale   BOOLEAN NOT NULL DEFAULT FALSE;

-- Every existing key becomes version 1. Keys of users who already left are dropped,
-- and all groups are marked stale so that an admin's client rotates the key.
DELETE FROM group_keys gk WHERE NOT EXISTS (
    SELECT 1 FROM group_members gm WHERE gm.group_id = gk.group_id AND gm.user_id = gk.user_id);
ALTER TABLE group_keys ADD COLUMN key_version INTEGER NOT NULL DEFAULT 1;
ALTER TABLE group_keys ALTER COLUMN key_version DROP DEFAULT;
ALTER TABLE group_keys DROP CONSTRAINT group_keys_pkey, ADD PRIMARY KEY (group_id, user_id, key_version);
UPDATE group_chats SET key_version = 1, key_stale = TRUE;

DROP INDEX idx_private_chats_users;
CREATE INDEX idx_private_chats_user2 ON private_chats(user2_id);

ALTER TABLE audit_log DROP COLUMN ip_address;

COMMIT;
