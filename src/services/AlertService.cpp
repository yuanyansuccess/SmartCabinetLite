/**
 * @file AlertService.cpp
 * @brief 告警业务服务实现
 * @author 袁燕
 */
#include "AlertService.h"

#include "db/AlertDAO.h"
#include "db/RecordDAO.h"
#include "common/Constants.h"
#include "common/PositionFormatter.h"  // 告警内容统一去柜号前缀
#include <QDebug>

/**
 * @brief 记录一条识别核验告警
 * @param userId 用户ID
 * @param toolId 工具ID
 * @param message 告警内容
 * @param entryType 业务入口，取 SC::ALERT_ENTRY_*；为空表示非借还/出入库场景
 */
void AlertService::recordVerifyAlert(int userId, int toolId, const QString& message,
                                     const QString& entryType) {
    db::AlertDAO alertDao;
    AlertLog alert;
    alert.typeId = 2;  // 流程校验类告警（四流程步骤3统一口径）
    alert.userId = userId;
    alert.toolId = toolId;
    alert.message = common::stripCabinetPrefix(message);
    alert.entryType = entryType;
    alert.status = SC::ALERT_UNHANDLED;
    alertDao.insertAlert(alert);
}

/**
 * @brief 查询告警类型字典
 * @return 元素含 typeId、typeCode、typeName、alertLevel 的数组
 */
QJsonArray AlertService::getAlertTypes() {
    db::AlertDAO dao;
    return dao.getAlertTypes();
}

/**
 * @brief 记录边缘机摄像头自检状态变化告警（复用 hw_fault 激活类型）
 * @param cameraId   摄像头编号，如 "CAM3"
 * @param oldStatus  变化前状态
 * @param newStatus  变化后状态
 * @note  类型编码经常量取，字典查不回 type_id（类型被停用）时只告警不写库，
 *        避免外键失败把 DB 错误抛到通信链路里
 */
void AlertService::recordCameraStatusChanged(const QString& cameraId,
                                             const QString& oldStatus,
                                             const QString& newStatus) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_HW_FAULT);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 摄像头状态变化告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_HW_FAULT;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    // 触发方已保证 newStatus 非 ok（恢复正常不触发），文案固定为异常变化
    alert.message = QString(QStringLiteral("边缘机摄像头 %1 状态异常变化：%2 → %3"))
                        .arg(cameraId, oldStatus, newStatus);
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 记录与边缘计算机通信中断告警（复用 hw_comm 激活类型）
 * @note  类型编码经常量取，字典查不回 type_id（类型被停用）时只告警不写库；
 *        触发方（MainWindow 的 onlineChanged 适配）只在由在线翻转为离线时调用，
 *        离线持续期间不会重复触发，本方法无去重负担
 */
void AlertService::recordEdgeOffline() {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_HW_COMM);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 边缘机离线告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_HW_COMM;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    // 两条离线路径（TCP断开立即判/周期帧15秒超时判）共用本方法，文案不写具体判定方式
    alert.message = QStringLiteral("与边缘机通信中断，出入库核对暂不可用，请检查连接");
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 记录磁盘空间不足告警（自动清理后仍不足时写系统告警）
 * @param directory      触发容量保护的目标目录
 * @param freePercent    清理后的可用百分比
 * @param minFreePercent 配置的最低可用百分比
 * @param deletedFiles   本次自动清理的旧文件个数
 * @param freedBytes     本次自动清理释放的字节数
 * @return 无；类型字典被停用时不写库并记警告
 */
void AlertService::recordDiskSpaceAlert(const QString& directory, int freePercent,
                                        int minFreePercent, int deletedFiles, qint64 freedBytes) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_DISK_SPACE);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 磁盘空间不足告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_DISK_SPACE;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    // 文案写清目录、当前比例、阈值和已自动清理结果，便于现场直接判断处置方向
    alert.message = QStringLiteral("磁盘空间不足：%1 可用比例 %2%，低于阈值 %3%；"
                                   "已自动清理 %4 个旧文件、释放 %5 KB，仍不足，请清理磁盘或调整日志/备份目录。")
                        .arg(directory)
                        .arg(freePercent)
                        .arg(minFreePercent)
                        .arg(deletedFiles)
                        .arg(freedBytes / 1024);
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 记录识别请求超时告警（链路通但重发后无回应，归系统告警大类）
 * @param requestId 超时的识别请求编号
 * @note  类型编码经常量取，字典查不回 type_id（类型被停用）时只告警不写库，
 *        避免外键失败把 DB 错误抛到通信链路里
 */
void AlertService::recordRecognizeTimeout(const QString& requestId) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_HW_COMM);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 识别请求超时告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_HW_COMM;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    // 链路正常但已发送3次（1次首发+2次重发）仍无回应：提示检查边缘计算机
    alert.message = QString(QStringLiteral("识别请求超时（编号%1），连接恢复后会自动补发，请检查边缘机连接。"))
                        .arg(requestId);
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 记录关柜失败告警（IO 板回报柜门未关到位，归系统告警大类）
 * @param userId  触发会话的当前用户ID
 * @param message IO 板回报的失败原因，为空时用默认文案
 * @param scene   业务场景（"借用归还"/"出入库"），写入告警文案便于区分来源
 * @note  复用已激活的硬件故障类型（hw_fault）；字典查不回 type_id 时只告警不写库，
 *        避免字典停用产生坏数据
 */
void AlertService::recordCabinetCloseFailed(int userId, const QString& message,
                                            const QString& scene) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_HW_FAULT);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 关柜失败告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_HW_FAULT;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    alert.userId = userId;
    // 文案明确故障来源与处置方向：柜门未关到位是 IO 板回报结果，提示检查 IO 板
    alert.message = common::stripCabinetPrefix(
        QStringLiteral("%1关柜失败：%2。可能是 IO 板异常或柜门未关到位，请检查 IO 板。")
            .arg(scene)
            .arg(message.isEmpty() ? QStringLiteral("IO 板回报柜门未关到位") : message));
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 记录识别故障告警（边缘机识别结果异常，归系统告警大类）
 * @param userId  触发会话的当前用户ID
 * @param message 告警内容（含货位数量对比等故障细节）
 * @note  类型编码经常量取，字典查不回 type_id（类型被停用）时只告警不写库；
 *        与借用归还核对失败、出入库识别异常共用识别故障类型
 */
void AlertService::recordRecogFaultAlert(int userId, const QString& message) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_RECOG_FAULT);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 识别故障告警跳过：字典中找不到已启用类型"
                   << SC::ALERT_TYPE_RECOG_FAULT;
        return;
    }
    AlertLog alert;
    alert.typeId = typeId;
    alert.userId = userId;
    alert.message = common::stripCabinetPrefix(message);
    alert.status = SC::ALERT_UNHANDLED;
    dao.insertAlert(alert);
}

/**
 * @brief 归还逾期时写一条操作告警（关联借用人与工具）
 * @param borrowerUserId 借用人ID（sys_alert.user_id，0时不关联用户）
 * @param toolId 关联工具ID（0时不关联工具）
 * @param message 告警内容（含工具名、编号、超期时长）
 * @param dedupeKey 记录去重键（如"记录#143"），非空且已有同键告警时跳过写入
 * @return true=本次写入一条告警；false=字典停用、重复或写入失败
 * @note 类型编码 overdue 在字典被停用时跳过写入并记警告，不产生坏数据
 */
bool AlertService::recordOverdueAlert(int borrowerUserId, int toolId, const QString& message,
                                      const QString& dedupeKey) {
    db::AlertDAO dao;
    const int typeId = dao.findTypeIdByCode(SC::ALERT_TYPE_OVERDUE);
    if (typeId <= 0) {
        qWarning() << "[AlertService] 逾期告警跳过：字典中找不到已启用类型" << SC::ALERT_TYPE_OVERDUE;
        return false;
    }
    if (!dedupeKey.isEmpty() && dao.hasAlertByTypeAndKeyword(SC::ALERT_TYPE_OVERDUE, dedupeKey)) {
        return false;
    }
    AlertLog alert;
    alert.typeId = typeId;
    alert.userId = borrowerUserId;
    alert.toolId = toolId;
    alert.message = common::stripCabinetPrefix(message);
    alert.status = SC::ALERT_UNHANDLED;
    return dao.insertAlert(alert) > 0;
}

/**
 * @brief 扫描超期未还记录并按记录去重写入逾期告警
 * @param overdueHours 超期判定兜底小时数（预计归还时间缺失时使用）
 * @return 实际写入的告警条数
 */
int AlertService::scanAndRecordOverdue(int overdueHours) {
    const QJsonArray records = db::RecordDAO().findOverdueBorrowingRecords(overdueHours);
    db::AlertDAO alertDao;
    int writtenCount = 0;
    const int recordCount = records.size();
    for (int recordIndex = 0; recordIndex < recordCount; ++recordIndex) {
        const QJsonObject record = records.at(recordIndex).toObject();
        const int recordId = record.value("recordId").toInt();
        const QString dedupeKey = QStringLiteral("记录#%1").arg(recordId);
        if (alertDao.hasAlertByTypeAndKeyword(SC::ALERT_TYPE_OVERDUE, dedupeKey)) {
            continue;
        }
        const QString message = QStringLiteral("工具「%1」编号[%2] 已超期未还（%3），借用人：%4（%5）")
                                    .arg(record.value("toolName").toString(),
                                         record.value("toolCode").toString(),
                                         record.value("overdueDetail").toString(),
                                         record.value("userName").toString(),
                                         dedupeKey);
        if (recordOverdueAlert(record.value("userId").toInt(), record.value("toolId").toInt(),
                               message, dedupeKey)) {
            ++writtenCount;
        }
    }
    return writtenCount;
}
