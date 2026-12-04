/**  
 * @file ReturnService.cpp
 * @brief 归还业务服务实现 - 超期计算、损坏检测
 * @author 袁燕
 */
#include "ReturnService.h"
#include "RecordDAO.h"
#include "ToolDAO.h"
#include <QDateTime>
#include <QDebug>
#include "common/Constants.h"
#include "AlertService.h"

using db::RecordDAO;
using db::ToolDAO;

ReturnService::ReturnService(int overdueHours, QObject* parent)
    : QObject(parent), m_overdueHours(overdueHours > 0 ? overdueHours : SC::ALERT_OVERDUE_HOURS) {}

/**
 * @brief 归还一批工具
 * @param recordIds 待归还的借用记录ID列表
 * @param userId 操作人ID
 * @param returnInfo 归还信息，含归还时间与工具状况
 * @return success=是否成功，count=成功归还条数，message=失败原因
 * @note 按工具状况回写位置与工具状态，整批在同一事务内完成，失败整体回滚
 */
ReturnService::Result ReturnService::returnTools(const QList<int>& recordIds, int userId, const QJsonObject& returnInfo) {
    Result r; r.success = false; r.count = 0;
    if (recordIds.isEmpty()) { r.message = "未选择归还项目"; return r; }

    RecordDAO recDao; 
    ToolDAO toolDao;
    QString now = QDateTime::currentDateTime().toString(SC::TIMESTAMP_FORMAT);
    QString condition = returnInfo["condition"].toString("正常"); // 工具状态：正常/损坏/丢失
    QString remark = returnInfo["remark"].toString("");
    QStringList failedNames;
    // 逾期明细先在事务内收集，整批成功后统一写告警，避免回滚后留下假告警
    struct OverdueEntry {
        int recordId;
        int userId;
        int toolId;
        QString message;
    };
    QList<OverdueEntry> overdueEntries;

    // 整批单事务：任一写失败整体回滚，杜绝"记录已归还但位置仍占用"的脏数据
    bool allOk = toolDao.transaction([&]() -> bool {

    for (int recId : recordIds) {
        QJsonObject rec = recDao.findById(recId);
        if (rec.isEmpty()) continue;

        int toolId = rec["toolId"].toInt();
        int mappingId = rec["mappingId"].toInt();  // 位置映射ID
        int qty = rec["borrowQty"].toInt();
        QString expectedReturnTime = rec["expectedReturnTime"].toString();
        QString borrowTime = rec["borrowTime"].toString();

        // 旧记录未保存位置映射ID时，按工具ID找回仍处于借出状态的位置映射，保证归还后位置可复位。
        // 丢失场景保持位置被占用，不做找回；找不到映射时跳过复位，仅完成记录归还。
        if (mappingId <= 0 && condition != "丢失") {
            const QJsonArray borrowedPositions = toolDao.findBorrowedOutPositions(0);
            for (int posIdx = 0; posIdx < borrowedPositions.size(); ++posIdx) {
                const QJsonObject posObj = borrowedPositions.at(posIdx).toObject();
                if (posObj.value("toolId").toInt() == toolId) {
                    mappingId = posObj.value("mappingId").toInt();
                    break;
                }
            }
        }

        // 计算是否超期：借用记录的预计归还时间优先，缺失时按借出时间加设置阈值兜底
        bool isOverdue = false;
        QString overdueDetail;
        QDateTime current = QDateTime::currentDateTime();
        QDateTime deadline = QDateTime::fromString(expectedReturnTime, SC::TIMESTAMP_FORMAT);
        if (!deadline.isValid()) {
            QDateTime borrowedAt = QDateTime::fromString(borrowTime, SC::TIMESTAMP_FORMAT);
            if (borrowedAt.isValid()) {
                deadline = borrowedAt.addSecs(static_cast<qint64>(m_overdueHours) * 3600);
            }
        }
        if (deadline.isValid() && current > deadline) {
            isOverdue = true;
            const qint64 lateMinutes = deadline.secsTo(current) / 60;
            overdueDetail = lateMinutes >= 60
                ? QStringLiteral("超期 %1 小时%2").arg(lateMinutes / 60)
                    .arg(lateMinutes % 60 > 0 ? QStringLiteral("%1 分钟").arg(lateMinutes % 60) : QString())
                : QStringLiteral("超期 %1 分钟").arg(lateMinutes);
        }

        // 构建归还备注
        QString returnRemark = condition;
        if (isOverdue) {
            returnRemark += QStringLiteral("（%1）").arg(overdueDetail);
        }
        if (!remark.isEmpty()) {
            returnRemark += " - " + remark;
        }

        // 完成归还
        if (recDao.completeReturn(recId, now, condition, userId, returnRemark)) {
            // 按位置维度归还：更新映射表status
            // 正常→in_stock，损坏→maintenance（映射表无maintenance状态，保持in_stock但tool_info标记maintenance）
            // 丢失→保持borrowed（位置仍被占用，工具丢失不在库）
            bool stepOk = true;
            if (mappingId > 0) {
                QString newStatus = (condition == "丢失") ? SC::TOOL_BORROWED : SC::TOOL_IN_STOCK;
                stepOk = toolDao.updateMappingStatus(mappingId, newStatus);
            }
            // 损坏的工具更新tool_info状态为maintenance
            if (stepOk && condition == "损坏") {
                stepOk = toolDao.updateStatus(toolId, SC::TOOL_MAINTENANCE);
            }
            // 正常归还：工具本体状态可能残留借出态，复位为在库，与位置映射状态保持一致。
            // 丢失场景不加此复位：位置仍被占用，工具保持借出态不参与在库统计。
            if (stepOk && condition == "正常") {
                stepOk = toolDao.updateStatus(toolId, SC::TOOL_IN_STOCK);
            }
            // 第二步写失败必须中断并回滚：否则出现"记录已还、位置仍占用"的脏数据
            if (!stepOk) {
                failedNames.append(rec["toolName"].toString().isEmpty()
                    ? QString("记录#%1").arg(recId) : rec["toolName"].toString());
                return false;
            }
            // 逾期归还写入操作告警：关联借用人（取记录里的借用人，非本次归还操作人）与工具
            if (isOverdue) {
                OverdueEntry entry;
                entry.recordId = recId;
                entry.userId = rec["userId"].toInt();
                entry.toolId = toolId;
                entry.message = QStringLiteral("工具「%1」编号[%2] 归还%3，借用人：%4（记录#%5）")
                    .arg(rec["toolName"].toString(), rec["toolCode"].toString(), overdueDetail,
                         rec["userName"].toString()).arg(recId);
                overdueEntries.append(entry);
            }
            ++r.count;
        } else {
            failedNames.append(rec["toolName"].toString().isEmpty()
                ? QString("记录#%1").arg(recId) : rec["toolName"].toString());
            return false;
        }
    }
    return true;
    });

    if (!allOk) {
        // 事务整体回滚：一件失败即全部未生效，避免"显示成功实际没还上"
        r.success = false;
        r.count = 0;
        r.message = QString("归还失败：本次操作已全部回滚，请重试\n失败工具：%1")
            .arg(failedNames.isEmpty() ? "--" : failedNames.join("、"));
        return r;
    }

    // 整批归还成功后统一落逾期操作告警；告警写入失败只记日志，不翻转归还结果
    for (const OverdueEntry& entry : overdueEntries) {
        AlertService().recordOverdueAlert(entry.userId, entry.toolId, entry.message,
                                          QStringLiteral("记录#%1").arg(entry.recordId));
    }

    r.success = (r.count == recordIds.size());
    if (r.count == recordIds.size()) {
        r.message = QString("成功归还 %1 件工具").arg(r.count);
        if (!overdueEntries.isEmpty()) {
            r.message += QStringLiteral("；其中 %1 件逾期已记操作告警").arg(overdueEntries.size());
        }
        if (condition != "正常") {
            r.message += "，状态：" + condition;
        }
    } else {
        r.message = "归还失败";
    }

    return r;
}

/**
 * @brief 查询所有待归还记录（不限用户，管理员视图），含借用中与已逾期
 * @param page 页码（从 1 开始）
 * @param pageSize 每页条数
 * @return 分页结果对象（含待归还记录列表与总数）
 */
QJsonObject ReturnService::getAllBorrowingRecords(int page, int pageSize) {
    RecordDAO dao;
    const QString statuses = SC::RECORD_BORROWING + "," + SC::RECORD_OVERDUE;
    return dao.findAll(0, 0, statuses, "", "", page, pageSize);
}
