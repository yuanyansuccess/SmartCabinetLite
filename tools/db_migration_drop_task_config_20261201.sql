-- ============================================================
-- 智能工具柜：删除任务配置相关表迁移脚本
-- 日期：2026-12-01
-- 适用：MySQL 5.7 / 库 smart_cabinet（utf8mb4）
-- 说明：只删除 task_type、task_type_tool 两张表。
--       借用流水表 tool_borrow_record 是本脚本的禁删对象，任何情况下都不得删除。
-- ============================================================

-- 【前置·强制】执行前必须先整库备份，并在测试库演练通过后在生产库执行。
-- 备份命令示例（在 Windows命令行执行，生成文件到 db_backup 目录）：
--   mysqldump -h 127.0.0.1 -P 3306 -u root -p --single-transaction --routines --triggers ^
--     --databases smart_cabinet > db_backup\smart_cabinet_before_drop_task_config_20261201.sql
-- 恢复演练示例（仅对临时库执行，禁止覆盖生产库）：
--   mysql -h 127.0.0.1 -P 3306 -u root -p < db_backup\smart_cabinet_before_drop_task_config_20261201.sql

-- 【第 0 步】外键依赖检查。
-- 下面的查询应返回 0 行；若返回记录，说明仍有表引用 task_type/task_type_tool，
-- 必须先由人工确认并处理依赖，否则后续 DROP 会被外键约束拒绝。
SELECT
    k.TABLE_NAME,
    k.COLUMN_NAME,
    k.CONSTRAINT_NAME,
    k.REFERENCED_TABLE_NAME,
    k.REFERENCED_COLUMN_NAME
FROM information_schema.KEY_COLUMN_USAGE k
WHERE k.TABLE_SCHEMA = DATABASE()
  AND ( k.REFERENCED_TABLE_NAME IN ('task_type', 'task_type_tool')
        OR k.TABLE_NAME IN ('task_type', 'task_type_tool') );

-- 【第 1 步】删除前状态基线，留档核对。
SELECT TABLE_NAME, TABLE_ROWS
FROM information_schema.TABLES
WHERE TABLE_SCHEMA = DATABASE()
  AND TABLE_NAME IN ('task_type', 'task_type_tool', 'tool_borrow_record');

-- 【第 2 步】删除任务配置两张表（先子表后父表）。
DROP TABLE IF EXISTS task_type_tool;
DROP TABLE IF EXISTS task_type;

-- 【第 3 步】收尾校验。
-- 3.1 期望结果：0 行，证明两张任务配置表已不存在。
SELECT TABLE_NAME
FROM information_schema.TABLES
WHERE TABLE_SCHEMA = DATABASE()
  AND TABLE_NAME IN ('task_type', 'task_type_tool');

-- 3.2 期望结果：1 行（tool_borrow_record），且 TABLE_ROWS 与第 1 步基线一致。
SELECT TABLE_NAME, TABLE_ROWS
FROM information_schema.TABLES
WHERE TABLE_SCHEMA = DATABASE()
  AND TABLE_NAME = 'tool_borrow_record';

-- 3.3 期望结果：正常返回记录数与最大流水号，证明借用流水数据完整保留。
SELECT COUNT(*) AS borrow_record_count, MAX(flow_no) AS last_flow_no
FROM tool_borrow_record;

-- ============================================================
-- 验收判据：
--   1) 第 0 步 0 行；
--   2) 第 3.1 步 0 行；
--   3) 第 3.2 步有且仅有 tool_borrow_record 一行；
--   4) 第 3.3 步 count 与迁移前一致（不为 0）。
-- 任一项不满足，立即用前置备份恢复后重新评估。
-- ============================================================
