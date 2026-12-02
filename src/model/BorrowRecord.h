/**
 * @file BorrowRecord.h
 * @brief 借用记录实体，字段与 tool_borrow_record 表对应
 * @author 袁燕
 */
#pragma once
#include <QString>
#include <QDateTime>

struct BorrowRecord {
    int     borrowId     = 0;  // 对应tool_borrow_record.record_id
    QString flowNo;            // 流水号
    int     userId       = 0;
    int     toolId       = 0;
    int     quantity     = 1;  // 对应tool_borrow_record.borrow_qty
    QDateTime borrowTime;
    QDateTime expectReturnTime;  // 对应tool_borrow_record.expected_return_time
    QDateTime actualReturnTime;
    QString status;            // borrowing/returned/overdue
    QString borrowReason;
    QString purposeType;       // 用途：borrow/quality/damage（用户在借还清单页打标）
    QString remark;
    QDateTime createdAt;

    // 关联展示字段
    QString userName;
    QString realName;
    QString toolCode;
    QString toolName;
    QString toolSpec;
    QString cabinetName;
};
