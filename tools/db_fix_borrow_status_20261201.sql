-- ============================================================
-- @file db_fix_borrow_status_20261201.sql
-- @brief 借用状态漂移检查与修复脚本（只读检查 + 两种修复方案，不自动执行）
-- @author 袁燕
--
-- 问题事实（2026-12-01 生产库 smart_cabinet 实测）：
--   借用记录 142（tool_id=28, mapping_id=26）与 143（tool_id=2, mapping_id=2）
--   均为 status='borrowing'，但三处状态不一致：
--     tool_borrow_record.status = borrowing
--     tool_info.status          = in_stock, current_qty = 0
--     tool_position_mapping.status = borrowed
--   即"记录说在借、位置说被占、工具本体说在库"，工具层状态与其余两处矛盾。
--
-- 使用说明：
--   1) 先执行【第一部分：只读检查】确认现状；
--   2) 按袁总拍板的数据口径，二选一执行【方案A】或【方案B】，不要两个都执行；
--   3) 修复前后均保留数据库备份，执行后在页面复核借用/归还/在库统计。
-- ============================================================


-- ============================================================
-- 第一部分：只读检查（可安全反复执行，不修改任何数据）
-- ============================================================

-- 1.1 查看这两条借用记录
SELECT r.record_id, r.tool_id, r.mapping_id, r.user_id, r.status AS record_status,
       r.borrow_time, r.expected_return_time, r.actual_return_time
FROM tool_borrow_record r
WHERE r.record_id IN (142, 143);

-- 1.2 查看关联工具本体状态
SELECT t.tool_id, t.tool_name, t.tool_code, t.status AS tool_status, t.current_qty, t.total_qty
FROM tool_info t
WHERE t.tool_id IN (28, 2);

-- 1.3 查看关联位置映射状态
SELECT m.mapping_id, m.tool_id, m.cabinet_id, m.layer, m.position, m.status AS mapping_status
FROM tool_position_mapping m
WHERE m.mapping_id IN (26, 2);

-- 1.4 三处状态对照（一眼看清漂移）
SELECT r.record_id, r.status AS record_status,
       t.status AS tool_status, t.current_qty,
       m.status AS mapping_status
FROM tool_borrow_record r
LEFT JOIN tool_info t ON r.tool_id = t.tool_id
LEFT JOIN tool_position_mapping m ON r.mapping_id = m.mapping_id
WHERE r.record_id IN (142, 143);

-- 1.5 全库扫描同类漂移（记录未归还、映射仍占用、工具本体却显示在库且数量为 0）
SELECT r.record_id, r.tool_id, r.mapping_id
FROM tool_borrow_record r
JOIN tool_info t ON r.tool_id = t.tool_id
JOIN tool_position_mapping m ON r.mapping_id = m.mapping_id
WHERE r.status IN ('borrowing', 'overdue')
  AND m.status = 'borrowed'
  AND t.status = 'in_stock'
  AND t.current_qty = 0;


-- ============================================================
-- 第二部分：修复方案（二选一，需先拍板数据口径）
-- ============================================================

-- ------------------------------------------------------------
-- 方案A：认定工具确实被借出（位置=borrowed 为权威），同步工具本体状态
--   适用口径：工具在借、尚未归还，位置映射状态是占用事实源。
--   动作：tool_info.status 改回 borrowed，current_qty 保持 0（不在库）。
--         借用记录 status 保持 borrowing 不动。
--   结果：三处一致（记录 borrowing / 位置 borrowed / 工具 borrowed）。
--   注意：THIS IS 数据口径修复，不改借用记录；若这两件工具实际已归还，
--         请改用方案B 结清记录，不要执行本方案。
-- ------------------------------------------------------------
-- BEGIN;
-- UPDATE tool_info
-- SET status = 'borrowed', current_qty = 0
-- WHERE tool_id IN (28, 2)
--   AND status = 'in_stock'
--   AND current_qty = 0;
-- COMMIT;


-- ------------------------------------------------------------
-- 方案B：认定工具实际已归还，结清借用记录并复位位置与工具本体
--   适用口径：工具已在库，借用人已归还，只是归还流程未正确落库。
--   动作：借用记录 status 置 returned，写实际归还时间；
--         位置映射 status 置 in_stock；
--         工具本体 status 置 in_stock、current_qty 保持 0 或按在库口径调整。
--   结果：三处一致（记录 returned / 位置 in_stock / 工具 in_stock）。
--   注意：执行前务必先核实这两件工具确已回到柜内，否则会造成账实不符。
-- ------------------------------------------------------------
-- BEGIN;
-- UPDATE tool_borrow_record
-- SET status = 'returned', actual_return_time = NOW()
-- WHERE record_id IN (142, 143)
--   AND status IN ('borrowing', 'overdue');
--
-- UPDATE tool_position_mapping
-- SET status = 'in_stock'
-- WHERE mapping_id IN (26, 2)
--   AND status = 'borrowed';
--
-- UPDATE tool_info
-- SET status = 'in_stock'
-- WHERE tool_id IN (28, 2)
--   AND status <> 'in_stock';
-- COMMIT;


-- ============================================================
-- 第三部分：修复后校验（两种方案执行完后均执行，确认无残留漂移）
-- ============================================================
-- SELECT r.record_id, r.status AS record_status,
--        t.status AS tool_status, t.current_qty,
--        m.status AS mapping_status
-- FROM tool_borrow_record r
-- LEFT JOIN tool_info t ON r.tool_id = t.tool_id
-- LEFT JOIN tool_position_mapping m ON r.mapping_id = m.mapping_id
-- WHERE r.record_id IN (142, 143);
