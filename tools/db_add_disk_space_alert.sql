-- 磁盘空间不足告警字典新增脚本
-- 用法：mysql --default-character-set=utf8mb4 -uroot -proot -D <库名> < 本文件
-- 需在 smart_cabinet 与 smart_cabinet_test 两个库各执行一次
-- 回滚：确认该类型告警记录为 0 后，UPDATE sys_alert_type SET is_active=0 WHERE type_code='disk_space';

INSERT INTO sys_alert_type (type_code, type_name, alert_level, sort_order, is_active)
SELECT 'disk_space', '磁盘空间不足', 'warn', 20, 1
WHERE NOT EXISTS (
    SELECT 1 FROM sys_alert_type WHERE type_code = 'disk_space'
);

SELECT type_id, type_code, type_name, alert_level, sort_order, is_active
FROM sys_alert_type WHERE type_code = 'disk_space';
