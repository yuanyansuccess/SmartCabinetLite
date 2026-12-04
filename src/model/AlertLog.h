/**
 * @file AlertLog.h
 * @brief 告警记录实体，字段与 sys_alert 及其关联字典表对应
 * @author 袁燕
 */
#pragma once
#include <QString>
#include <QDateTime>

struct AlertLog {
    int     alertId      = 0;
    int     typeId       = 0;  // 引用sys_alert_type.type_id
    QString typeCode;  // 类型编码(来自JOIN)
    QString typeName;  // 类型显示名(来自JOIN)
    QString alertLevel;  // 告警级别(来自JOIN sys_alert_type.alert_level)
    int     userId       = 0;
    int     toolId       = 0;
    int     recordId     = 0;
    QString message;           // 对应sys_alert.content
    QString entryType;  // 业务入口：sys_alert.entry_type，见 SC::ALERT_ENTRY_*；非流程校验告警为空
    QString status;  // 告警处理状态：unhandled|handled|ignored
    QDateTime handledAt;
    QString handledBy;         // 对应sys_alert.handler_id（显示时转为用户名）
    QDateTime createdAt;

    // 关联展示字段
    QString userName;
    QString realName;
    QString toolName;
    QString flowNo;
};
