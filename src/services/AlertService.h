/**
 * @file AlertService.h
 * @brief 告警业务服务（告警业务的唯一入口，页面不再直连AlertDAO）
 * @author 袁燕
 */
#pragma once
#include <QString>
#include <QJsonObject>
#include <QJsonArray>

class AlertService {
public:
    AlertService() = default;

    // ── 写路径 ──

    /// 记录流程校验异常告警（借用/归还/入库/出库四流程步骤3共用同一处理）
    /// 用户点"忽略"或核对倒计时超时后调用；typeId固定2（流程校验类），状态固定未处理
    /// @param toolId 关联工具ID（无法确定时传0，入库/出库等场景可为0）
    void recordVerifyAlert(int userId, int toolId, const QString& message);

    /**
     * @brief 记录识别故障告警（边缘机识别结果异常，归系统告警大类）
     * @param userId  触发会话的当前用户ID
     * @param message 告警内容（含货位数量对比等故障细节）
     * @note  复用已激活的识别故障类型（recog_fault），无需重复建字典；
     *        类型字典被停用（is_active=0）时跳过写入并告警，不产生坏数据
     */
    void recordRecogFaultAlert(int userId, const QString& message);

    /**
     * @brief 记录边缘机摄像头自检状态异常变化告警（周期帧逐帧对比触发）
     * @param cameraId   摄像头编号，如 "CAM3"
     * @param oldStatus  变化前状态（ok/offline）
     * @param newStatus  变化后状态（触发方保证非 ok，恢复不触发）
     * @note  复用已激活的硬件故障类型（hw_fault），无需新增字典；
     *        类型字典被停用（is_active=0）时跳过写入并告警，不产生坏数据
     */
    void recordCameraStatusChanged(const QString& cameraId,
                                   const QString& oldStatus,
                                   const QString& newStatus);

    /**
     * @brief 记录与边缘计算机通信中断告警（链路由在线判离线时触发）
     * @note  复用已激活的硬件通讯故障类型（hw_comm），无需新增字典；
     *        两条离线路径（TCP断开立即判/周期帧15秒超时判）都只在状态翻转时
     *        触发一次，本方法无重复写入风险；链路恢复不告警（与摄像头告警同语义：
     *        告警只记异常出现，不记恢复）
     */
    void recordEdgeOffline();

    /**
     * @brief 记录识别请求超时告警（链路通但重发3次仍无回应，或链路恢复补发仍失败）
     * @param requestId 超时的识别请求编号
     * @note  复用已激活的硬件通讯故障类型（hw_comm），与链路离线告警同一分类；
     *        类型字典被停用（is_active=0）时跳过写入并告警，不产生坏数据；
     *        同一请求重发次数用尽只会触发一次（onScanTimeout 在 failed 置位后不再重入该分支）
     */
    void recordRecognizeTimeout(const QString& requestId);

    /**
     * @brief 记录关柜失败告警（IO 板回报柜门未关到位，归系统告警大类）
     * @param userId  触发会话的当前用户ID
     * @param message IO 板回报的失败原因（为空时用默认文案）
     * @param scene   业务场景（"借用归还"/"出入库"），写入告警文案便于区分来源
     * @note  复用已激活的硬件故障类型（hw_fault），不新建字典；
     *        类型字典被停用（is_active=0）时跳过写入并告警，不产生坏数据
     */
    void recordCabinetCloseFailed(int userId, const QString& message,
                                  const QString& scene = QStringLiteral("借用归还"));

    /**
     * @brief 归还逾期时写一条操作告警（关联借用人与工具）
     * @param borrowerUserId 借用人ID（sys_alert.user_id，0时不关联用户）
     * @param toolId 关联工具ID（0时不关联工具）
     * @param message 告警内容（含工具名、编号、超期时长）
     * @note 类型编码 overdue 在字典被停用时跳过写入并记警告，不产生坏数据
     */
    void recordOverdueAlert(int borrowerUserId, int toolId, const QString& message);

    // ── 读路径（告警域查询统一入口） ──

    /// 所有启用的告警类型（筛选下拉）
    QJsonArray getAlertTypes();
};
