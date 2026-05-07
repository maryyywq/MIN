-- =====================================================
-- Скрипт создания схемы БД мессенджера для PostgreSQL
-- Версия: 1.0
-- =====================================================

-- Удаляем таблицы, если они уже существуют (для чистоты)
DROP TABLE IF EXISTS attachments CASCADE;
DROP TABLE IF EXISTS messages CASCADE;
DROP TABLE IF EXISTS group_members CASCADE;
DROP TABLE IF EXISTS group_chats CASCADE;
DROP TABLE IF EXISTS private_chats CASCADE;
DROP TABLE IF EXISTS audit_log CASCADE;
DROP TABLE IF EXISTS user_sessions CASCADE;
DROP TABLE IF EXISTS users CASCADE;

-- =====================================================
-- 1. Пользователи
-- =====================================================
CREATE TABLE users (
    id            SERIAL PRIMARY KEY,
    username      TEXT NOT NULL UNIQUE,
    password_hash CHAR(60) NOT NULL,       -- Хеш пароля (bcrypt/argon2)
    display_name  TEXT,
    created_at    TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    last_seen     TIMESTAMPTZ,
    avatar_url    TEXT,                -- URL или путь к аватару
    status        TEXT DEFAULT 'offline' CHECK (status IN ('online', 'offline')),
    CONSTRAINT unique_username UNIQUE (username);
);

COMMENT ON TABLE users IS 'Учётные записи пользователей';
COMMENT ON COLUMN users.username IS 'Уникальный логин';
COMMENT ON COLUMN users.password_hash IS 'Хеш пароля с солью (например, bcrypt)';
COMMENT ON COLUMN users.display_name IS 'Отображаемое имя';
COMMENT ON COLUMN users.last_seen IS 'Время последней активности';
COMMENT ON COLUMN users.status IS 'Текущий статус пользователя';

-- =====================================================
-- 2. Личные чаты (только для двух участников)
-- =====================================================
CREATE TABLE private_chats (
    id         SERIAL PRIMARY KEY,
    user1_id   INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    user2_id   INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    -- Гарантируем, что пара (user1, user2) уникальна и user1_id < user2_id
    CONSTRAINT private_chats_unique_pair UNIQUE (user1_id, user2_id),
    CONSTRAINT private_chats_order CHECK (user1_id < user2_id)
);

COMMENT ON TABLE private_chats IS 'Личные чаты между двумя пользователями';
COMMENT ON COLUMN private_chats.user1_id IS 'Первый участник (ID меньше второго)';
COMMENT ON COLUMN private_chats.user2_id IS 'Второй участник (ID больше первого)';

-- Индекс для быстрого поиска чата по участникам
CREATE INDEX idx_private_chats_users ON private_chats(user1_id, user2_id);

-- =====================================================
-- 3. Групповые чаты
-- =====================================================
CREATE TABLE group_chats (
    id          SERIAL PRIMARY KEY,
    name        TEXT NOT NULL,
    owner_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    description TEXT,
    avatar_url  TEXT
);

COMMENT ON TABLE group_chats IS 'Групповые чаты (беседы)';
COMMENT ON COLUMN group_chats.owner_id IS 'Создатель и администратор группы';
COMMENT ON COLUMN group_chats.description IS 'Описание группы';
COMMENT ON COLUMN group_chats.avatar_url IS 'URL или путь к аватару группы';

-- =====================================================
-- 4. Участники групповых чатов
-- =====================================================
CREATE TABLE group_members (
    group_id   INTEGER NOT NULL REFERENCES group_chats(id) ON DELETE CASCADE,
    user_id    INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    role       TEXT NOT NULL DEFAULT 'member' CHECK (role IN ('admin', 'member')),
    joined_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (group_id, user_id)
);

COMMENT ON TABLE group_members IS 'Связь пользователей с группами и их роли';
COMMENT ON COLUMN group_members.role IS 'Роль: admin (администратор) или member (участник)';

CREATE INDEX idx_group_members_user ON group_members(user_id);

-- =====================================================
-- 5. Сообщения
-- =====================================================
CREATE TABLE messages (
    id                SERIAL PRIMARY KEY,
    chat_type         TEXT NOT NULL CHECK (chat_type IN ('private', 'group')),
    chat_id           INTEGER NOT NULL,  -- ID из private_chats или group_chats
    sender_id         INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    content           TEXT NOT NULL,
    content_encrypted BOOLEAN DEFAULT FALSE,  -- Флаг шифрования содержимого в БД
    sent_at           TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    edited_at         TIMESTAMPTZ,
    deleted           BOOLEAN DEFAULT FALSE,  -- Мягкое удаление
    thread_root_id    INTEGER REFERENCES messages(id) ON DELETE CASCADE, -- Корень треда
    reply_to_id       INTEGER REFERENCES messages(id) ON DELETE SET NULL, -- Ответ на конкретное сообщение
    forwarded_from_id INTEGER REFERENCES messages(id) ON DELETE SET NULL, -- Источник пересылки
    -- Дополнительные метаданные в JSON (можно хранить информацию о доставке и т.д.)
    metadata          JSONB DEFAULT '{}'::JSONB
);

COMMENT ON TABLE messages IS 'Все сообщения (личные, групповые, в тредах)';
COMMENT ON COLUMN messages.chat_type IS 'Тип чата: private или group';
COMMENT ON COLUMN messages.chat_id IS 'ID чата (из private_chats или group_chats)';
COMMENT ON COLUMN messages.content_encrypted IS 'Указывает, зашифровано ли поле content на уровне приложения';
COMMENT ON COLUMN messages.deleted IS 'Флаг мягкого удаления (сообщение скрыто, но не удалено)';
COMMENT ON COLUMN messages.thread_root_id IS 'ID корневого сообщения треда (NULL для обычных сообщений)';
COMMENT ON COLUMN messages.reply_to_id IS 'ID сообщения, на которое дан прямой ответ';
COMMENT ON COLUMN messages.forwarded_from_id IS 'ID исходного сообщения при пересылке';
COMMENT ON COLUMN messages.metadata IS 'Дополнительные данные в формате JSON (например, информация о прочтении)';

-- Индексы для быстрой выборки сообщений
CREATE INDEX idx_messages_chat ON messages(chat_type, chat_id, sent_at DESC);
CREATE INDEX idx_messages_thread ON messages(thread_root_id, sent_at);
CREATE INDEX idx_messages_sender ON messages(sender_id, sent_at);
CREATE INDEX idx_messages_forwarded ON messages(forwarded_from_id) WHERE forwarded_from_id IS NOT NULL;

-- Индекс для поиска по содержимому (опционально, если нужен полнотекстовый поиск)
-- CREATE INDEX idx_messages_content_gin ON messages USING gin(to_tsvector('russian', content));

-- =====================================================
-- 6. Вложения (файлы)
-- =====================================================
CREATE TABLE attachments (
    id           SERIAL PRIMARY KEY,
    message_id   INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,
    file_name    TEXT NOT NULL,
    file_path    TEXT NOT NULL,          -- Путь к файлу на сервере или в хранилище
    mime_type    TEXT,
    size_bytes   BIGINT,
    uploaded_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

COMMENT ON TABLE attachments IS 'Файлы, прикреплённые к сообщениям';
COMMENT ON COLUMN attachments.file_path IS 'Физический путь к файлу или URI в облачном хранилище';

CREATE INDEX idx_attachments_message ON attachments(message_id);

-- =====================================================
-- 7. Логирование событий (аудит)
-- =====================================================
CREATE TABLE audit_log (
    id          SERIAL PRIMARY KEY,
    event_type  TEXT NOT NULL,
    user_id     INTEGER REFERENCES users(id) ON DELETE SET NULL,
    ip_address  INET,                    -- IP-адрес клиента
    details     JSONB,                   -- Дополнительная информация в JSON
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

COMMENT ON TABLE audit_log IS 'Журнал событий (входы, действия, запуск/остановка сервера)';
COMMENT ON COLUMN audit_log.event_type IS 'Тип события: user_login, user_logout, server_start, server_stop, message_deleted и т.д.';
COMMENT ON COLUMN audit_log.details IS 'Детали события в формате JSON';

CREATE INDEX idx_audit_log_user_time ON audit_log(user_id, created_at DESC);
CREATE INDEX idx_audit_log_event_type ON audit_log(event_type);

-- =====================================================
-- 8. Сессии пользователей (для аутентификации)
-- =====================================================
CREATE TABLE user_sessions (
    token       TEXT PRIMARY KEY,         -- UUID или JWT токен
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    expires_at  TIMESTAMPTZ NOT NULL,
    ip_address  INET,
    device_info TEXT,
    last_active TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

COMMENT ON TABLE user_sessions IS 'Активные сессии пользователей';
COMMENT ON COLUMN user_sessions.token IS 'Уникальный токен сессии (UUID)';
COMMENT ON COLUMN user_sessions.expires_at IS 'Время истечения сессии';

CREATE INDEX idx_sessions_user ON user_sessions(user_id);
CREATE INDEX idx_sessions_expires ON user_sessions(expires_at);

-- =====================================================
-- Дополнительные представления (views) для удобства
-- =====================================================

-- Представление для списка чатов пользователя
CREATE OR REPLACE VIEW user_chats AS
    -- Личные чаты
    SELECT 
        u.id AS user_id,
        'private' AS chat_type,
        pc.id AS chat_id,
        CASE WHEN pc.user1_id = u.id THEN u2.display_name ELSE u1.display_name END AS chat_name,
        CASE WHEN pc.user1_id = u.id THEN u2.avatar_url ELSE u1.avatar_url END AS chat_avatar,
        pc.created_at,
        NULL AS description
    FROM users u
    JOIN private_chats pc ON (u.id = pc.user1_id OR u.id = pc.user2_id)
    JOIN users u1 ON pc.user1_id = u1.id
    JOIN users u2 ON pc.user2_id = u2.id
    UNION ALL
    -- Групповые чаты
    SELECT 
        gm.user_id,
        'group' AS chat_type,
        gc.id AS chat_id,
        gc.name AS chat_name,
        gc.avatar_url AS chat_avatar,
        gc.created_at,
        gc.description
    FROM group_members gm
    JOIN group_chats gc ON gm.group_id = gc.id;

COMMENT ON VIEW user_chats IS 'Список всех чатов (личных и групповых), доступных пользователю';

-- Представление для последних сообщений в каждом чате (для отображения списка чатов)
CREATE OR REPLACE VIEW last_chat_messages AS
    SELECT DISTINCT ON (chat_type, chat_id)
        chat_type,
        chat_id,
        id AS message_id,
        sender_id,
        content,
        sent_at,
        deleted
    FROM messages
    WHERE deleted = FALSE
    ORDER BY chat_type, chat_id, sent_at DESC;

COMMENT ON VIEW last_chat_messages IS 'Последнее сообщение в каждом чате (для предпросмотра)';

-- =====================================================
-- Пример функции для проверки существования личного чата
-- =====================================================
CREATE OR REPLACE FUNCTION get_or_create_private_chat(p_user1 INTEGER, p_user2 INTEGER)
RETURNS INTEGER AS $$
DECLARE
    v_chat_id INTEGER;
    v_min_id INTEGER;
    v_max_id INTEGER;
BEGIN
    -- Упорядочиваем ID для соблюдения ограничения
    v_min_id := LEAST(p_user1, p_user2);
    v_max_id := GREATEST(p_user1, p_user2);
    
    -- Проверяем существование чата
    SELECT id INTO v_chat_id
    FROM private_chats
    WHERE user1_id = v_min_id AND user2_id = v_max_id;
    
    -- Если не найден, создаём
    IF v_chat_id IS NULL THEN
        INSERT INTO private_chats (user1_id, user2_id)
        VALUES (v_min_id, v_max_id)
        RETURNING id INTO v_chat_id;
    END IF;
    
    RETURN v_chat_id;
END;
$$ LANGUAGE plpgsql;

COMMENT ON FUNCTION get_or_create_private_chat IS 'Возвращает ID личного чата между двумя пользователями, создавая его при необходимости';

-- =====================================================
-- 9. Статусы доставки и прочтения сообщений
-- =====================================================
CREATE TABLE message_status (
    message_id  INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    status      TEXT NOT NULL CHECK (status IN ('sent', 'delivered', 'read')),
    updated_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    PRIMARY KEY (message_id, user_id)
);

COMMENT ON TABLE message_status IS 'Статусы доставки и прочтения сообщений для каждого получателя';
COMMENT ON COLUMN message_status.status IS 'sent - отправлено сервером, delivered - доставлено клиенту, read - прочитано пользователем';

-- Индексы для быстрой выборки непрочитанных сообщений пользователя
CREATE INDEX idx_message_status_user ON message_status(user_id, status);
CREATE INDEX idx_message_status_message ON message_status(message_id);

-- =====================================================
-- 10. Реакции на сообщения
-- =====================================================
CREATE TABLE reactions (
    id          SERIAL PRIMARY KEY,
    message_id  INTEGER NOT NULL REFERENCES messages(id) ON DELETE CASCADE,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    emoji       TEXT NOT NULL,
    created_at  TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    UNIQUE (message_id, user_id, emoji)
);

COMMENT ON TABLE reactions IS 'Реакции пользователей на сообщения (эмодзи)';
COMMENT ON COLUMN reactions.emoji IS 'Символ эмодзи или его текстовое представление';

CREATE INDEX idx_reactions_message ON reactions(message_id);
CREATE INDEX idx_reactions_user ON reactions(user_id);

-- Таблица для хранения публичных ключей пользователей
CREATE TABLE user_keys (
    user_id INTEGER PRIMARY KEY REFERENCES users(id) ON DELETE CASCADE,
    public_key TEXT NOT NULL,           -- Публичный ключ в формате Base64
    created_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP,
    updated_at TIMESTAMPTZ DEFAULT CURRENT_TIMESTAMP
);

CREATE TABLE IF NOT EXISTS group_keys (
    group_id    INTEGER NOT NULL REFERENCES group_chats(id) ON DELETE CASCADE,
    user_id     INTEGER NOT NULL REFERENCES users(id) ON DELETE CASCADE,
    encrypted_key TEXT NOT NULL,
    PRIMARY KEY (group_id, user_id)
);