/**
 * @file RecordDAO.h
 * @brief 借用记录数据访问对象 — QJsonObject API + 实体类API + 操作日志查询
 * @author 袁燕
 */
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QDateTime>
#include <QDate>
#include "model/BorrowRecord.h"
#include "BaseDAO.h"

namespace db {

class RecordDAO : public BaseDAO {
public:
    RecordDAO() = default;

    // ═══════════════════════════════════════════════
    // QJsonObject API（Service层使用）
    // ═══════════════════════════════════════════════
    // 写入一条借用记录，返回 record_id（失败返回-1）
    int         insert(const QJsonObject& record);
    // 按记录ID查询借用详情
    QJsonObject findById(int recordId);
    // 多条件分页查询借用记录
    // 入参：status 状态过滤，支持逗号分隔多状态（如"borrowing,overdue"），为空不过滤
    QJsonObject findAll(int userId, int toolId, const QString& status,
                        const QString& startDate, const QString& endDate,
                        int page, int pageSize);
    QJsonArray  findOverdueBorrowingRecords(int overdueHours);  ///< 查询已过截止且在借/逾期的记录，含超期明细
    // 归还确认：写入归还时间/状态/操作人，返回是否成功
    bool        completeReturn(int recordId, const QString& returnTime,
                               const QString& condition, int operatorId, const QString& remark);
    // 借出转出库：把该工具仍在借（借用中/已逾期）的记录一并结清
    // 入参：toolId工具ID, operatorId操作人ID, remark写入备注（说明结清原因）
    // 返回：true=执行成功（无在借记录也算成功）；false=写库失败
    bool        finishBorrowsByCheckout(int toolId, int operatorId, const QString& remark);
    // 查询某工具的最近N条借用记录（用于工具详情对话框展示）
    QJsonArray  findByToolId(int toolId, int limit = 5);
    // 按位置映射ID查询借用记录（工具详情按位置过滤）
    QJsonArray  findByMappingId(int mappingId, int limit = 20);
    // 查询操作日志（sys_operation_log）：入库/出库记录
    QJsonObject findLastOperationLog(const QString& toolCode, const QString& operationType);
    // 查询指定工具的操作日志清单
    QJsonArray  findOperationLogs(const QString& toolCode, const QString& operationType,
                                  const QString& positionKeyword, int limit = 10);
    // 按用户查询借用记录（普通用户借用明细页/功能主页用）
    // 入参：userId用户ID, limit返回条数上限
    // 返回：QList<BorrowRecord> 该用户的借用流水（按借用时间倒序）
    QList<BorrowRecord> findBorrowsByUser(int userId, int limit);
    // 按用途查询借用记录（工具报损查询页用）
    // 入参：purpose用途取值（borrow/quality/damage）, limit返回条数上限
    // 返回：匹配用途的借用流水（按借用时间倒序）
    QList<BorrowRecord> findBorrowsByPurpose(const QString& purpose, int limit);
    /**
     * @brief 判断用户是否仍有未归还工具（借用中/已逾期；出库 checked_out 不计）
     * @param userId 用户ID
     * @return true=存在未归还的借用记录
     */
    bool        hasActiveBorrowsByUser(int userId);
    // 通过借用记录ID查询关联工具信息（tool_id和tool_code）
    QJsonObject findToolInfoByRecordId(int recordId);
    // 写入一条操作日志，返回log_id（失败返回-1）
    int         insertOperationLog(int userId, const QString& operationType,
                                  const QString& targetType, const QString& targetId,
                                  const QString& content, const QString& ipAddress = "127.0.0.1");
    // 分页查询指定类型的操作日志（含操作人信息），返回 {list, total}
    QJsonObject findOperationLogsByType(const QString& operationType, int page, int pageSize);
    // 分页查询全部类型的操作日志（含操作人信息），返回 {list, total}
    QJsonObject findOperationLogsAll(int page, int pageSize);
    // 分页查询入库类操作日志（正常入库 checkin + 错放入库 misplaced），返回 {list, total}
    QJsonObject findCheckinLogs(int page, int pageSize);
    // 台账统计（LedgerStatsPage数据源）
    // 返回：QJsonObject含totalBorrows/totalReturns/currentBorrowed/overdueCount/activeUsers
    //      + categoryStats（按品类件数）
    QJsonObject getLedgerStats();
    QJsonArray findOperationReviewAll();  ///< 查询业务复核视图全部记录，按操作时间倒序

    static BorrowRecord borrowFromQuery(const QSqlQuery& q);
};

} // namespace db
