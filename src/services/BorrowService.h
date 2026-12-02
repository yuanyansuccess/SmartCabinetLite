/**
 * @file BorrowService.h
 * @brief 借用业务服务 - 表单校验、错误处理
 * @author 袁燕
 */
#pragma once
#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QList>

class BorrowService : public QObject {
    Q_OBJECT
public:
    explicit BorrowService(QObject* parent = nullptr);
    /**
     * 借用结果。失败时 recordId = 0，表示未创建记录。
     */
    struct Result { bool success = false; QString message; int recordId = 0; };

    /**
     * @brief 借用工具
     * @param userId 用户ID
     * @param toolId 工具ID
     * @param mappingId 位置映射ID（按位置维度借用，更新映射表状态为已借出）
     * @param quantity 数量
     * @param reason 借用原因
     * @param expectedReturnTime 预计归还时间
     * @param flowNo 流水号
     * @param machineGroupId 本机组ID（机组隔离校验）
     * @param purpose 用途：borrow借用/quality质检/damage报损，默认 borrow（管理员借用页不提供打标入口）
     * @return 借用结果
     */
    Result borrowTool(int userId, int toolId, int mappingId, int quantity, const QString& reason,
                      const QString& expectedReturnTime, const QString& flowNo,
                      int machineGroupId = 0, const QString& purpose = QStringLiteral("borrow"));

    QJsonObject getAllRecords(int page = 1, int pageSize = 20);  // 所有借用记录

    /**
     * @brief 生成流水号
     * @param reason 借用原因
     * @return 流水号（格式：JH-MMdd-XXhhmm）
     */
    QString generateFlowNo(const QString& reason);

    /**
     * @brief 获取所有在库工具
     * @param page 页码
     * @param pageSize 每页数量
     * @return 工具列表
     */
    QJsonObject getAllInStockTools(int page = 1, int pageSize = 100, int machineGroupId = 0);
};
