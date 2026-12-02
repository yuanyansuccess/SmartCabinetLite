-- ============================================================================
-- db_migration_name_login_20261201.sql — 姓名登录改造：角色合并与用户字段清理
--
-- 【执行前必读】
-- 1) 必须在维护窗口、停止上位机程序后执行；执行期间禁止任何登录与数据写入。
-- 2) 必须先做物理备份，例如：
--    mysqldump -uroot -p --single-transaction --routines --triggers smart_cabinet
--      > db_backup/smart_cabinet_20261201_before_name_login.sql
--    备份文件确认非空后再往下执行。
-- 3) 第 3 节起全部为 DDL。MySQL 的 DDL 会隐式提交事务且不可回滚，
--    因此第 1、2 节的事务一旦执行完成就无法通过 ROLLBACK 撤销；
--    DDL 中途失败只能从备份恢复后重来，不要在原库上反复试。
-- 4) 第 0 节检查结果必须人工核对到期望值，任何一项不符合就停止，不要继续。
-- ============================================================================

USE smart_cabinet;

-- ── 0. 前置检查（只读，逐项核对期望值） ────────────────────────────────

-- 0.1 未注销账号的姓名重名（期望 0 行；重名会导致改名后无法唯一登录）
SELECT real_name, COUNT(*) AS cnt
FROM sys_user WHERE status <> 'deleted'
GROUP BY real_name HAVING COUNT(*) > 1;

-- 0.2 姓名为空或 NULL（期望 0 行）
SELECT user_id, username, real_name, status
FROM sys_user WHERE real_name IS NULL OR TRIM(real_name) = '';

-- 0.3 未注销账号的姓名与注销账号现有 username 撞名（期望 0 行）
SELECT u.user_id, u.real_name, d.username AS occupied_by_deleted
FROM sys_user u
JOIN sys_user d ON d.username = u.real_name
WHERE u.status <> 'deleted' AND d.status = 'deleted';

-- 0.4 注销账号加 del_ 前缀后互相撞名（期望 0 行）
SELECT username, COUNT(*) AS cnt
FROM (SELECT CONCAT('del_', username) AS username
      FROM sys_user WHERE status = 'deleted') t
GROUP BY username HAVING COUNT(*) > 1;

-- 0.4b 未注销账号姓名与其他账号现有 username 交叉撞名（期望 0 行；
--      交换姓名时逐行更新会触发唯一键冲突，必须人工调整后再执行第 2 节）
SELECT u.user_id, u.real_name, other.username AS occupied_by
FROM sys_user u
JOIN sys_user other ON other.username = u.real_name
WHERE u.status <> 'deleted' AND other.user_id <> u.user_id;

-- 0.5 指向 sys_department 的外键（确认仅 fk_user_dept、fk_mg_dept 两条）
SELECT CONSTRAINT_NAME, TABLE_NAME, COLUMN_NAME, REFERENCED_TABLE_NAME
FROM information_schema.KEY_COLUMN_USAGE
WHERE TABLE_SCHEMA = DATABASE() AND REFERENCED_TABLE_NAME = 'sys_department';

-- 0.6 用户表索引（确认 work_no 唯一索引实际名，当前实测为 uk_work_no；
--     另确认 uk_username 存在——步骤 4 将删除它并改建条件唯一索引）
SHOW INDEX FROM sys_user;

-- 0.7 视图与触发器（确认无对象引用将被删除的列）
SELECT TABLE_NAME, VIEW_DEFINITION FROM information_schema.VIEWS
WHERE TABLE_SCHEMA = DATABASE();
SELECT TRIGGER_NAME, EVENT_OBJECT_TABLE, ACTION_STATEMENT
FROM information_schema.TRIGGERS WHERE TRIGGER_SCHEMA = DATABASE();

-- 0.8 机组表是否已存在 dept_name 列（有返回行则第 3.3 节的 ADD COLUMN 保持注释）
SHOW COLUMNS FROM machine_group LIKE 'dept_name';

-- ── 1. 角色合并：原双重身份账号统一为 admin ─────────────────────────────

START TRANSACTION;
UPDATE sys_user SET role = 'admin' WHERE role = 'manager';
COMMIT;
SELECT role, COUNT(*) AS cnt FROM sys_user GROUP BY role;  -- 期望无 manager

-- ── 2. 用户名改为姓名：注销账号先加前缀腾位，再改未注销账号 ────────────

START TRANSACTION;
UPDATE sys_user SET username = CONCAT('del_', username)
WHERE status = 'deleted' AND username NOT LIKE 'del\_%';
UPDATE sys_user SET username = real_name WHERE status <> 'deleted';
COMMIT;
SELECT user_id, username, real_name, status, role FROM sys_user ORDER BY user_id;

-- ── 3. DDL 清理（隐式提交，执行后不可回滚） ────────────────────────────

-- 3.1 删除 work_no 列：唯一索引当前实测名为 uk_work_no，
--     若 0.6 显示实际名不同，请把下一条语句的索引名替换为实际名后再执行。
ALTER TABLE sys_user DROP INDEX uk_work_no;
ALTER TABLE sys_user DROP COLUMN work_no;

-- 3.2 删除 sys_user 的部门外键与 dept_id 列（外键名见 0.5，实测 fk_user_dept）
ALTER TABLE sys_user DROP FOREIGN KEY fk_user_dept;
ALTER TABLE sys_user DROP COLUMN dept_id;

-- 3.2b 删除联系方式列（已随 2026-12-01 窗口执行，此处保留语句供审计；
--      重复执行会报 1091“列不存在”，属预期，直接跳过即可）
ALTER TABLE sys_user DROP COLUMN phone;
ALTER TABLE sys_user DROP COLUMN email;

-- 3.3 机组表部门信息回填后删列：
--     MySQL 5.7 不支持 ADD COLUMN IF NOT EXISTS。执行前先看 0.8 的结果：
--     若无 dept_name 列，先取消下一条语句的注释并执行；若已存在则保持注释。
-- ALTER TABLE machine_group ADD COLUMN dept_name VARCHAR(64) NULL COMMENT '原所属部门名称';
UPDATE machine_group mg
LEFT JOIN sys_department d ON mg.dept_id = d.dept_id
SET mg.dept_name = COALESCE(d.dept_name, mg.dept_name);

-- 外键名见 0.5，实测 fk_mg_dept
ALTER TABLE machine_group DROP FOREIGN KEY fk_mg_dept;
ALTER TABLE machine_group DROP COLUMN dept_id;

-- 3.4 部门字典表已无引用，删除
DROP TABLE sys_department;

-- ── 4. 姓名的条件唯一约束（注销后姓名可复用） ───────────────────────────
-- 统一口径：禁用算重名、注销不算重名，姓名可被新用户复用。
-- 原 uk_username 是全表唯一索引，注销记录会继续占用姓名键，导致代码层
-- 查重通过但 insertUser 写库报重复键（返回 -1，前端只看到"创建失败"）。
-- MySQL 5.7 不支持部分索引，用生成列 + NULL 不参与唯一约束实现：
--   status='deleted' 时生成列为 NULL（多个 NULL 互不冲突，姓名释放）；
--   其余状态生成列等于 username（禁用仍占用，与查重口径一致）。
-- 原始 username/real_name 保留供审计追溯。
ALTER TABLE sys_user DROP INDEX uk_username;
ALTER TABLE sys_user
  ADD COLUMN username_active VARCHAR(255)
    GENERATED ALWAYS AS (IF(status = 'deleted', NULL, username)) STORED,
  ADD UNIQUE INDEX uk_sys_user_username_active (username_active);

-- ── 5. 收尾校验（全部执行并人工核对） ──────────────────────────────────

SHOW COLUMNS FROM sys_user;
SHOW INDEX FROM sys_user;
SELECT role, COUNT(*) AS cnt FROM sys_user GROUP BY role;               -- 只有 user/admin
SELECT COUNT(*) AS deleted_table_left FROM information_schema.TABLES
WHERE TABLE_SCHEMA = DATABASE() AND TABLE_NAME = 'sys_department';       -- 期望 0
SELECT COUNT(*) AS empty_username FROM sys_user
WHERE username IS NULL OR TRIM(username) = '';                           -- 期望 0
-- 条件唯一约束校验：注销行生成列应为 NULL（不占姓名键），其余行应等于 username
SELECT user_id, username, real_name, status, username_active
FROM sys_user ORDER BY user_id;
SELECT COUNT(*) AS active_name_without_key FROM sys_user
WHERE status <> 'deleted' AND username_active IS NULL;                   -- 期望 0
SELECT COUNT(*) AS active_name_mismatch FROM sys_user
WHERE status <> 'deleted' AND username_active <> username;               -- 期望 0
