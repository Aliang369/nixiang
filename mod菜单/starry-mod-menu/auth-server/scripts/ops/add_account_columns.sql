-- =====================================================================
--  add_account_columns.sql —— 社区账号（auth_mode=account）上线前置 DDL
--
--  适用：MySQL 5.7 / 8.0、MariaDB 10.2+；**可重复执行**（每条都先查
--        information_schema 再决定是否 DDL，跑第二遍不报错也不重复加）。
--  执行：mysql -h<host> -u<user> -p <db> < add_account_columns.sql
--        （口令交互输入，不要写进命令行历史/脚本/仓库）
--  时机：发布窗口内「先跑本脚本 → 再重启 auth-server」。
--
--  为什么不在服务启动时做：
--  auth_events 实测仅数千行（2026-12-01：3609 行），ALTER/CREATE INDEX 锁表风险很低；
--  结构变更统一前置到本脚本是为了可重复执行、发布窗口可控、避免每次启动拿元数据锁。
--  app/main.py 的 ensure_schema() 在 MySQL 上**只检测缺列并打 warning**，不再 DDL；
--  真正的结构变更由本脚本（部署前置步骤）完成。
--  注：MySQL 5.7 没有 CREATE INDEX CONCURRENTLY；表很小可直接执行，低峰更稳妥，
--      或用 pt-online-schema-change / gh-ost 跑同一条 CREATE INDEX。
-- =====================================================================

SET NAMES utf8mb4;

DROP PROCEDURE IF EXISTS _acct_add_column;
DROP PROCEDURE IF EXISTS _acct_add_index;
DROP PROCEDURE IF EXISTS _acct_relax_card_id;

DELIMITER $$

-- 加列：列已存在则跳过
CREATE PROCEDURE _acct_add_column(IN p_table VARCHAR(64), IN p_col VARCHAR(64), IN p_ddl TEXT)
BEGIN
  IF NOT EXISTS (
    SELECT 1 FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND COLUMN_NAME = p_col
  ) THEN
    SET @ddl = CONCAT('ALTER TABLE `', p_table, '` ADD COLUMN `', p_col, '` ', p_ddl);
    PREPARE stmt FROM @ddl;
    EXECUTE stmt;
    DEALLOCATE PREPARE stmt;
  END IF;
END$$

-- 加索引：同名索引已存在 或 首列还不存在 则跳过
CREATE PROCEDURE _acct_add_index(IN p_table VARCHAR(64), IN p_index VARCHAR(64), IN p_cols TEXT)
BEGIN
  IF NOT EXISTS (
    SELECT 1 FROM information_schema.STATISTICS
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table AND INDEX_NAME = p_index
  ) AND EXISTS (
    SELECT 1 FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = p_table
       AND COLUMN_NAME = SUBSTRING_INDEX(p_cols, ',', 1)
  ) THEN
    SET @ddl = CONCAT('CREATE INDEX `', p_index, '` ON `', p_table, '` (', p_cols, ')');
    PREPARE stmt FROM @ddl;
    EXECUTE stmt;
    DEALLOCATE PREPARE stmt;
  END IF;
END$$

-- session_tokens.card_id 放开非空（账号会话没有卡密）；已经可空则跳过
CREATE PROCEDURE _acct_relax_card_id()
BEGIN
  IF EXISTS (
    SELECT 1 FROM information_schema.COLUMNS
     WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'session_tokens'
       AND COLUMN_NAME = 'card_id' AND IS_NULLABLE = 'NO'
  ) THEN
    SET @ddl = 'ALTER TABLE `session_tokens` MODIFY COLUMN `card_id` INT NULL';
    PREPARE stmt FROM @ddl;
    EXECUTE stmt;
    DEALLOCATE PREPARE stmt;
  END IF;
END$$

DELIMITER ;

-- ---------------------------------------------------------------- 1. 会话表
CALL _acct_add_column('session_tokens', 'wp_user_id',  'INT NULL');
CALL _acct_add_column('session_tokens', 'wp_username', 'VARCHAR(64) NULL');
CALL _acct_relax_card_id();

-- ---------------------------------------------------------------- 2. 在线表
CALL _acct_add_column('online_presence', 'wp_user_id', 'INT NULL');
CALL _acct_add_column('online_presence', 'identity',   'VARCHAR(8) NULL');
CALL _acct_add_column('online_presence', 'created_at', 'DATETIME NULL');
CALL _acct_add_column('online_presence', 'card_verified_at',      'DATETIME NULL');
CALL _acct_add_column('online_presence', 'last_authenticated_at', 'DATETIME NULL');
CALL _acct_add_column('online_presence', 'guest_seen_at', 'DATETIME NULL');

-- ---------------------------------------------------------------- 3. 事件表
--  以下列原先由服务启动期兜底添加，现全部前置到这里。
CALL _acct_add_column('auth_events', 'result',    'VARCHAR(8) NULL');
CALL _acct_add_column('auth_events', 'reason',    'VARCHAR(32) NULL');
CALL _acct_add_column('auth_events', 'ip',        'VARCHAR(45) NULL');
CALL _acct_add_column('auth_events', 'ip_forwarded', 'VARCHAR(45) NULL');
CALL _acct_add_column('auth_events', 'ua',        'VARCHAR(120) NULL');
CALL _acct_add_column('auth_events', 'request_id', 'VARCHAR(36) NULL');
CALL _acct_add_column('auth_events', 'suppressed', 'INT NOT NULL DEFAULT 0');
CALL _acct_add_column('auth_events', 'last_occurred_at', 'DATETIME NULL');
CALL _acct_add_column('auth_events', 'identity',  'VARCHAR(8) NULL');
CALL _acct_add_column('auth_events', 'wp_user_id', 'INT NULL');

-- ---------------------------------------------------------------- 4. 账号维度索引
--  索引名必须与 app/main.py 的 _ACCOUNT_INDEXES 一致（启动期守卫按名字查重）。
CALL _acct_add_index('session_tokens',  'ix_session_tokens_wp_user_id',  'wp_user_id');
CALL _acct_add_index('online_presence', 'ix_online_presence_wp_user_id', 'wp_user_id');
CALL _acct_add_index('auth_events',     'ix_auth_events_wp_user_id',     'wp_user_id');

DROP PROCEDURE IF EXISTS _acct_add_column;
DROP PROCEDURE IF EXISTS _acct_add_index;
DROP PROCEDURE IF EXISTS _acct_relax_card_id;
