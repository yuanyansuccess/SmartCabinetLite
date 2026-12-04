-- @file db_add_aircraft_serial_20261202.sql
-- @brief 为工具主档增加空军编号拆分字段：飞机号(2位)+序号(3位)
-- @author 袁燕
-- 存量数据不自动编造，新列默认为空串，由工具管理页逐条维护
ALTER TABLE tool_info ADD COLUMN aircraft_no VARCHAR(4) NOT NULL DEFAULT '';
ALTER TABLE tool_info ADD COLUMN serial_no VARCHAR(6) NOT NULL DEFAULT '';
