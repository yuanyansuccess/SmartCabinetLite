-- 告警业务入口字段：代码写入时显式标注来源，复核视图按此字段区分业务
-- 一次性迁移：只加列并回填已有错放告警，不改动 content（视图还按 content 反查工具名）
ALTER TABLE sys_alert ADD COLUMN entry_type VARCHAR(16) NOT NULL DEFAULT '' COMMENT '业务入口：借用/归还、出库/入库' AFTER content;

-- 存量回填：仅错放类型（type_id=2），按原入口文案归类；未登记的保持空，由视图显示 --
UPDATE sys_alert SET entry_type = '借用/归还'
WHERE type_id = 2 AND (
    content LIKE '借用归还会话检测到错放：%'
    OR content LIKE '工具核对异常%'
);

UPDATE sys_alert SET entry_type = '出库/入库'
WHERE type_id = 2 AND entry_type = '' AND (
    content LIKE '出入库核对检测到错放：%'
    OR content LIKE '出库核对不一致：%'
    OR content LIKE '入库校验异常%'
    OR content LIKE '%被放置到错误货位%'
    OR content LIKE '%RFID检测位置异常%'
    OR content LIKE '%柜位不匹配%'
);
