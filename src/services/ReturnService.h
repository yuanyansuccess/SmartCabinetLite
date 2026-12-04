/**
 * @file ReturnService.h
 * @brief 归还业务服务 - 超期计算、损坏检测
 * @author 袁燕
 */
#pragma once
#include <QObject>
#include <QJsonObject>
#include <QList>
#include "common/Constants.h"

class ReturnService : public QObject {
    Q_OBJECT
public:
    /**
     * @brief 构造归还服务
     * @param overdueHours 归还超期兜底阈值（小时），借用记录无预计归还时间时按借出时间加此时长判定；由页面从系统设置注入
     * @param parent 父对象
     */
    explicit ReturnService(int overdueHours = SC::ALERT_OVERDUE_HOURS, QObject* parent = nullptr);

    /** 归还结果。失败时 success=false 且 count=0（不放行"部分成功即算成功"） */
    struct Result {
        bool success = false;
        QString message;
        int count = 0;
    };

    /**
     * @brief 归还工具（支持损坏检测）
     * @param recordIds 借用记录ID列表
     * @param userId 操作人ID
     * @param returnInfo 归还信息（condition/remark）
     * @return 归还结果
     */
    Result returnTools(const QList<int>& recordIds, int userId, const QJsonObject& returnInfo = QJsonObject());

    QJsonObject getAllBorrowingRecords(int page = 1, int pageSize = 20);  // 所有位置待归还

private:
    int m_overdueHours = SC::ALERT_OVERDUE_HOURS;  // 无预计归还时间时的超期兜底阈值（小时）
};
