-- 业务复核视图：把操作告警、借用明细、操作日志统一成一张复核表
-- 一事一行：借用/归还取借用记录；出入库取操作日志；告警取错放/登录超次及未被借用记录覆盖的逾期
-- 工具状态口径：damage=报损，quality=送检，其它=正常
CREATE OR REPLACE VIEW v_operation_review AS
SELECT
    x.event_time,
    x.user_name,
    x.operation_type,
    x.tool_name,
    x.alert_result,
    x.tool_status,
    x.event_detail,
    x.source_type,
    x.source_key,
    x.sort_time
FROM (
    -- 借用：每次借用记录一行
    SELECT
        COALESCE(DATE_FORMAT(br.borrow_time, '%Y-%m-%d %H:%i:%s'), '') AS event_time,
        COALESCE(u.real_name, u.username, '未知') AS user_name,
        '借用' AS operation_type,
        COALESCE(ti.tool_name, '--') AS tool_name,
        '' AS alert_result,
        CASE br.purpose_type WHEN 'damage' THEN '报损' WHEN 'quality' THEN '送检' ELSE '正常' END AS tool_status,
        CONCAT(IF(COALESCE(br.borrow_reason, '') = '', '借用登记', br.borrow_reason),
               IF(COALESCE(br.remark, '') = '', '', CONCAT('；', br.remark))) AS event_detail,
        '借用明细' AS source_type,
        CONCAT('B', br.record_id) AS source_key,
        br.borrow_time AS sort_time
    FROM tool_borrow_record br
    LEFT JOIN sys_user u ON u.user_id = br.user_id
    LEFT JOIN tool_info ti ON ti.tool_id = br.tool_id

    UNION ALL

    -- 归还：有实际归还时间的记录再出一行
    SELECT
        COALESCE(DATE_FORMAT(br.actual_return_time, '%Y-%m-%d %H:%i:%s'), '') AS event_time,
        COALESCE(u.real_name, u.username, '未知') AS user_name,
        '归还' AS operation_type,
        COALESCE(ti.tool_name, '--') AS tool_name,
        '' AS alert_result,
        CASE br.purpose_type WHEN 'damage' THEN '报损' WHEN 'quality' THEN '送检' ELSE '正常' END AS tool_status,
        CONCAT('实际归还',
               IF(COALESCE(br.remark, '') = '', '', CONCAT('；', br.remark))) AS event_detail,
        '借用明细' AS source_type,
        CONCAT('R', br.record_id) AS source_key,
        br.actual_return_time AS sort_time
    FROM tool_borrow_record br
    LEFT JOIN sys_user u ON u.user_id = br.user_id
    LEFT JOIN tool_info ti ON ti.tool_id = br.tool_id
    WHERE br.actual_return_time IS NOT NULL

    UNION ALL

    -- 出入库：只取最终出入库日志，轮次日志不重复展示
    SELECT
        COALESCE(DATE_FORMAT(l.created_at, '%Y-%m-%d %H:%i:%s'), '') AS event_time,
        COALESCE(u.real_name, u.username, '未知') AS user_name,
        CASE l.operation_type WHEN 'checkin' THEN '入库' WHEN 'checkout' THEN '出库' ELSE '' END AS operation_type,
        COALESCE(ti.tool_name, '--') AS tool_name,
        '' AS alert_result,
        COALESCE((
            SELECT CASE b.purpose_type WHEN 'damage' THEN '报损' WHEN 'quality' THEN '送检' ELSE '正常' END
            FROM tool_borrow_record b
            WHERE b.tool_id = ti.tool_id
            ORDER BY b.borrow_time DESC LIMIT 1
        ), '正常') AS tool_status,
        LEFT(COALESCE(l.content, ''), 200) AS event_detail,
        '操作日志' AS source_type,
        CONCAT('L', l.log_id) AS source_key,
        l.created_at AS sort_time
    FROM sys_operation_log l
    LEFT JOIN sys_user u ON u.user_id = l.user_id
    LEFT JOIN tool_info ti ON ti.tool_code = l.target_id
    WHERE l.operation_type IN ('checkin', 'checkout')

    UNION ALL

    -- 告警：错放、登录超次，以及未被借用记录覆盖的逾期告警
    SELECT
        COALESCE(DATE_FORMAT(a.created_at, '%Y-%m-%d %H:%i:%s'), '') AS event_time,
        CASE WHEN at.type_code = 'login_fail' THEN '未知用户'
             ELSE COALESCE(u.real_name, u.username, '未知') END AS user_name,
        CASE at.type_code
            WHEN 'mismatch' THEN COALESCE(a.entry_type, '')
            WHEN 'login_fail' THEN '登录校验'
            WHEN 'overdue' THEN '归还检查'
            ELSE ''
        END AS operation_type,
        CASE WHEN at.type_code = 'login_fail' THEN '--'
             ELSE COALESCE(
                 matched.tool_name,
                 (SELECT ti3.tool_name FROM tool_borrow_record bo
                  JOIN tool_info ti3 ON ti3.tool_id = bo.tool_id
                  WHERE bo.record_id = a.record_id LIMIT 1),
                 '--'
             ) END AS tool_name,
        CASE at.type_code
            WHEN 'mismatch' THEN '工具错放'
            WHEN 'overdue' THEN '逾期'
            WHEN 'login_fail' THEN '登录超次'
            ELSE ''
        END AS alert_result,
        CASE WHEN at.type_code = 'login_fail' THEN '--'
             ELSE COALESCE((
                 SELECT CASE b.purpose_type WHEN 'damage' THEN '报损' WHEN 'quality' THEN '送检' ELSE '正常' END
                 FROM tool_borrow_record b
                 JOIN tool_info t2 ON t2.tool_id = b.tool_id
                 WHERE t2.tool_name = matched.tool_name
                 ORDER BY b.borrow_time DESC LIMIT 1
             ), '正常') END AS tool_status,
        COALESCE(a.content, '') AS event_detail,
        '操作告警' AS source_type,
        CONCAT('A', a.alert_id) AS source_key,
        a.created_at AS sort_time
    FROM sys_alert a
    LEFT JOIN sys_alert_type at ON at.type_id = a.type_id
    LEFT JOIN sys_user u ON u.user_id = a.user_id
    LEFT JOIN tool_info matched ON matched.tool_id = COALESCE(
        (SELECT ti2.tool_id FROM tool_info ti2
         WHERE a.content LIKE CONCAT('%', ti2.tool_code, '%')
         ORDER BY CHAR_LENGTH(ti2.tool_code) DESC LIMIT 1),
        (SELECT ti4.tool_id FROM tool_info ti4
         WHERE a.content LIKE CONCAT('%', ti4.tool_name, '%')
         ORDER BY CHAR_LENGTH(ti4.tool_name) DESC LIMIT 1)
    )
    WHERE at.type_code IN ('mismatch', 'overdue', 'login_fail')
      AND NOT (at.type_code = 'overdue' AND EXISTS (
          SELECT 1 FROM tool_borrow_record bo
          WHERE bo.record_id = a.record_id AND bo.status = 'overdue'
      ))
) x
ORDER BY x.sort_time DESC;
