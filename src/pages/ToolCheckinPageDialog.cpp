/**
 * @file ToolCheckinPageDialog.cpp
 * @brief 工具出入库-弹窗流程（开箱环节 / 关柜检查结果对话框）
 * @author 袁燕
 *
 * 本文件实现上述功能，成员函数声明见 ToolCheckinPage.h。
 * 流程：确认单据后弹出统一弹窗（先显示"正在打开柜体"，开柜成功后原地切换为
 *       "柜体已打开+单据摘要"，全程只有一个页面），用户按单据取放工具并关闭
 *       柜门后逐项执行并检查，最后在结果页展示检查结论
 *       （成功项已写记录，未完成项红字提示且不写记录）。
 */

#include "ToolCheckinPage.h"
#include "ui_ToolCheckinPage.h"
#include <QTableWidget>  // 单据摘要与检查结果表格
#include "utils/StyleHelper.h"
#include "components/DrawerOpeningDialog.h"
#include "components/ResultDialog.h"
#include "components/BaseDialog.h"  // drainEventDispatch：exec 前排空事件派发
#include "components/FlowDialogs.h"
#include "services/ToolService.h"       // 入库落库唯一业务入口
#include "services/CheckoutService.h"  // 出库落库唯一业务入口
#include "services/AlertService.h"     // 错放告警的唯一业务入口
#include "common/Constants.h"
#include "common/StatusDisplay.h"
#include "db/RecordDAO.h"
#include "components/MessageDialog.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QTimer>  // 关柜等待超时计时（柜体打开后起算）
#include <QJsonDocument>
#include <QAbstractItemView>  // 摘要表按像素滚动（触屏拖动跟手）
#include <QGuiApplication>    // 取屏幕可用高度，限制弹窗不超出屏幕
#include <QScreen>
// ═══════════ 开箱环节：柜体打开动画 + 单据摘要 ═══════════

/**
 * @brief 构建"开柜+取放工具"统一弹窗（开柜中与柜体已打开共用同一个页面）
 * @param items 本次要展示的出入库单据（首次=全量单据；重新开柜整理=未通过项）
 * @return 新建弹窗指针（显示与关闭由调用方负责）
 * @note 弹窗初始为"正在打开柜体"并禁用下一步按钮；开柜成功后由 applyOpenOpenedState
 *       原地切换标题、提示文案与按钮，全程只有一个页面，避免两个弹窗先后出现造成画面跳闪。
 *       窗口高度按摘要表可见行数计算并限制在屏幕内，摘要表按窗口可用高度反算，
 *       多出的单据条目由表格滚动承接，底部按钮不受单据条数影响，始终留在窗口内
 */
DrawerOpeningDialog* ToolCheckinPage::buildOpenExecuteDialog(const QList<OrderRow>& items) {
    // 摘要表布局常量：行高、最多铺开行数、表头高度
    const int kRowHeight      = 36;
    const int kMaxPreviewRows = 6;
    const int kHeaderHeight   = 38;
    // 弹窗内除摘要表外的固定高度：标题、开柜动画、提示文案（柜体已打开时为两行）、
    // 底部按钮行、上下边距与各处间距，含字体行距余量
    const int kFixedPartsHeight = 360;
    const int kMinDialogHeight  = 480;
    const int kScreenMargin     = 80;   // 为任务栏与窗口装饰预留的上下余量，弹窗不贴屏幕边缘

    const int previewRows = qMin(static_cast<int>(items.size()), kMaxPreviewRows);
    const int wantedTableHeight = previewRows * kRowHeight + kHeaderHeight;

    // 窗口按摘要表可见行数给足高度；屏幕较小时以可用高度为上限，弹窗不超出屏幕
    QScreen* screen = QGuiApplication::primaryScreen();
    const int screenLimit = screen
        ? qMax(kMinDialogHeight, screen->availableGeometry().height() - kScreenMargin)
        : qMax(kMinDialogHeight, kFixedPartsHeight + wantedTableHeight);
    const int dialogHeight = qBound(kMinDialogHeight,
                                    kFixedPartsHeight + wantedTableHeight,
                                    screenLimit);
    // 由窗口可用高度反算摘要表高度：固定部分加表格高度不超过窗口高度，底部按钮行才有位置
    const int tableHeight = qBound(kHeaderHeight + kRowHeight,
                                   qMin(wantedTableHeight, dialogHeight - kFixedPartsHeight),
                                   kMaxPreviewRows * kRowHeight + kHeaderHeight);

    auto* dlg = new DrawerOpeningDialog(QStringLiteral("工具出入库"),
        QStringLiteral("正在打开柜体"),
        QStringLiteral("系统正在下发开锁指令，请稍候…"), 32, 60, this);
    // 应用级模态：弹窗期间屏蔽主页面操作（与原模态等待框的行为一致）
    dlg->setWindowModality(Qt::ApplicationModal);
    dlg->setFixedSize(560, dialogHeight);
    // 先按"柜体已打开"状态的最长文案预留按钮宽度，再切回开柜中文案：
    // 这样开柜成功时按钮变成"我已关柜，开始核对 →"不会被裁切，且按钮宽度全程不变（无跳动）
    dlg->setNextButtonText(QStringLiteral("我已关柜，开始核对 →"));
    dlg->setNextButtonText(QStringLiteral("开柜中…"));
    dlg->setNextEnabled(false);

    // 单据摘要表：类型/工具名称/位置（用户照单操作）
    auto* orderTable = new QTableWidget();
    orderTable->setColumnCount(3);
    orderTable->setHorizontalHeaderLabels({QStringLiteral("类型"), QStringLiteral("工具名称"), QStringLiteral("位置")});
    orderTable->verticalHeader()->setVisible(false);
    orderTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    orderTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    // 样式分三层：表格容器（边框/圆角/正文字号）、单元格（内边距无边框）、表头（灰底加粗小字号）
    orderTable->setStyleSheet(QString(
        "QTableWidget { border:1px solid #f0f0f0; background:#fff; border-radius:10px; "
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + "; outline:none; }"
        "QTableWidget::item { padding:6px 10px; border:none; outline:none; }"
        "QHeaderView::section { background:#f8f9fb; color:#666; font-weight:600; " + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + "; padding:8px; border:none; }"
    ));
    // 列宽策略：类型列固定80px，工具名与位置列按剩余宽度均分拉伸
    orderTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    orderTable->setColumnWidth(0, 80);
    orderTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    orderTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);

    orderTable->setRowCount(items.size());
    for (int i = 0; i < items.size(); ++i) {
        bool isIn = (items[i].type != QStringLiteral("out"));
        auto* typeItem = new QTableWidgetItem(isIn ? QStringLiteral("入库") : QStringLiteral("出库"));
        // 类型着色与全站语义一致：绿=入库、橙=出库
        typeItem->setForeground(QColor(isIn ? "#43a047" : "#e67e22"));
        typeItem->setTextAlignment(Qt::AlignCenter);
        orderTable->setItem(i, 0, typeItem);
        orderTable->setItem(i, 1, new QTableWidgetItem(items[i].toolName));
        auto* posItem = new QTableWidgetItem(items[i].position.isEmpty() ? QStringLiteral("--") : items[i].position);
        posItem->setTextAlignment(Qt::AlignCenter);
        orderTable->setItem(i, 2, posItem);
        orderTable->setRowHeight(i, kRowHeight);
    }
    // 表格高度由窗口可用高度反算：可见行数之外由表格自身滚动承接，不把底部按钮顶出窗口
    orderTable->setFixedHeight(tableHeight);
    // 按像素滚动并接入触屏手势：单据条目多时手指可直接拖动清单，无需去点细滚动条
    FlowDialogs::enableTouchScroll(orderTable);
    dlg->bodyLayout()->addWidget(orderTable);
    return dlg;
}

/**
 * @brief 统一弹窗切换到"柜体已打开"状态：更新标题、提示文案与按钮，并启动关柜等待计时
 * @param dlg 统一弹窗指针（空指针直接返回，不做处理）
 * @note 关柜等待超时从此刻起算：超时后提示用户确认柜门已关并放弃本次（零写库）
 */
void ToolCheckinPage::applyOpenOpenedState(DrawerOpeningDialog* dlg) {
    if (!dlg) return;
    dlg->setTitleText(QStringLiteral("柜体已打开"));
    dlg->setDescHtml(QStringLiteral(
        "柜体已自动打开，请按单据放入或取出工具。<br/>"
        "完成后请<b>关闭柜门</b>并点击下一步，系统将逐项检查并记录。"));
    // 按钮文案按出入库场景定制：由"关柜"驱动核对（点此按钮顶替关柜信号）
    dlg->setNextButtonText(QStringLiteral("我已关柜，开始核对 →"));
    dlg->setNextEnabled(true);
    m_openDialogOpened = true;
    if (m_closeWaitTimer) {
        m_closeWaitTimer->start(SC::CABINET_CLOSE_WAIT_MS);
    }
}
// ═══════════ 关柜检查：逐项执行 + 结果展示 ═══════════

// 结果页高度预算：行高与结果表 setRowHeight(40) 一致，最多铺开 6 行；
// 提示行按含换行与内边距的保守高度计入，保证底部按钮行始终留在窗口内
struct ResultDialogSize {
    int dialogHeight;  ///< 弹窗高度（下限 480，上限为屏幕可用高度减边距）
    int tableHeight;   ///< 结果表高度（按窗口可用高度反算并钳制）
};

// 结果页可选提示行的保守高度（用于弹窗高度预算）
static const int kMisplacedLabelHeight = 56;  // 错放提示行
static const int kStockHintHeight      = 64;  // 全柜核对提示行
static const int kTipLabelHeight       = 24;  // 未完成项说明行

/**
 * @brief 按结果表行数与提示行高度计算结果页弹窗高度与结果表高度
 * @param rowCount         结果表行数
 * @param extraLabelHeight 结果表之外的提示行折算高度
 * @return 弹窗与结果表高度：短单据保持 480 下限，单据行多或提示行多时按内容增高并以
 *         屏幕可用高度封顶；结果表按窗口可用高度反算，多余行由表格自身滚动承接，
 *         底部按钮行始终留在窗口内
 * @note  与开箱弹窗 buildOpenExecuteDialog 同一套高度预算口径
 */
static ResultDialogSize calcResultDialogSize(int rowCount, int extraLabelHeight) {
    const int kRowHeight        = 40;   // 与结果表 setRowHeight(40) 一致
    const int kMaxVisibleRows   = 6;
    const int kHeaderHeight     = 38;
    const int kFixedPartsHeight = 300;  // 图标、标题、按钮行、边距与间距
    const int kMinDialogHeight  = 480;
    const int kScreenMargin     = 80;   // 为任务栏与窗口装饰预留的上下余量

    const int visibleRows = qMin(rowCount, kMaxVisibleRows);
    const int wantedTableHeight = visibleRows * kRowHeight + kHeaderHeight;
    const int needed = kFixedPartsHeight + extraLabelHeight + wantedTableHeight;

    QScreen* screen = QGuiApplication::primaryScreen();
    const int screenLimit = screen
        ? qMax(kMinDialogHeight, screen->availableGeometry().height() - kScreenMargin)
        : qMax(kMinDialogHeight, needed);
    const int dialogHeight = qBound(kMinDialogHeight, needed, screenLimit);
    const int tableHeight = qBound(kHeaderHeight + kRowHeight,
                                   qMin(wantedTableHeight, dialogHeight - kFixedPartsHeight - extraLabelHeight),
                                   kMaxVisibleRows * kRowHeight + kHeaderHeight);
    return {dialogHeight, tableHeight};
}

/**
 * @brief 把一条错放明细拼成界面与告警共用的文案
 * @param m 错放明细
 * @return 文案；应放货位为空表示该工具不属于本单、无从给出应放货位，只报"某货位有错放工具"
 */
static QString misplacedText(const ToolService::RecogMisplaced& m) {
    const QString toolText = m.toolName.isEmpty() ? m.toolCode : m.toolName;
    if (m.expectedPosition.isEmpty()) {
        return QStringLiteral("%1 货位有错放工具（%2）").arg(m.actualPosition, toolText);
    }
    return QStringLiteral("「%1」实际在 %2，应放 %3").arg(toolText, m.actualPosition, m.expectedPosition);
}

/**
 * @brief 出入库核对发现错放时写一条操作告警
 * @param userId    当前操作人 ID
 * @param misplaced 本轮识别出的错放明细（含货位与异常工具）
 * @return 无
 * @note  复用流程校验类告警类型，经告警服务写入，页面不直接访问数据库；
 *        与"识别清单为空或覆盖不全"的识别故障告警语义不同，两者互不替代
 */
static void writeMisplacedAlert(int userId, const QList<ToolService::RecogMisplaced>& misplaced) {
    if (misplaced.isEmpty()) return;
    QStringList tips;
    for (const auto& m : misplaced) {
        tips << misplacedText(m);
    }
    const QString message = QStringLiteral("出入库核对检测到错放：") + tips.join(QStringLiteral("；"));
    AlertService().recordVerifyAlert(userId, 0, message);
}

/**
 * @brief 错放工具按错误位置写库后的强提醒弹窗
 * @param parent 父窗口
 * @param count 已按错误位置更新为在库状态的工具件数
 * @return 无
 * @note 只在确有工具状态被改动时弹出：让操作人当场知晓"库已更新但货位映射未改"，必须人工整理
 */
static void showMisplacedWriteWarning(QWidget* parent, int count) {
    if (count <= 0) return;
    MessageDialog::showWarning(parent, QStringLiteral("工具已按错误位置入库"),
        QStringLiteral("库已更新，但有 %1 件按错误位置入库（货位映射未改）。\n"
                       "请人工移到正确货位。")
            .arg(count));
}

/**
 * @brief 关柜检查：按边缘机比对结论逐项执行并显示结果
 * @param items         已通过校验的出入库指令列表（入库行已分配好位置）
 * @param compareItems  边缘机比对结论（与 items 同序）：Matched 项才写库，其余红字展示
 * @param misplaced     错放明细（结果页提示行，并写一条操作告警）
 *
 * 执行约定：比对通过的项写库并写操作日志（入库 checkin / 出库 checkout）；
 * 比对未过的项红字提示原因且不写任何记录。
 */
void ToolCheckinPage::showCheckResultDialog(const QList<OrderRow>& items,
                                            const QList<ToolService::RecogCompareItem>& compareItems,
                                            const QList<ToolService::RecogMisplaced>& misplaced,
                                            const ToolService::RecogStockOutcome& stockOutcome,
                                            int round, int maxRounds) {
    int userId = m_user["userId"].toInt();
    if (userId <= 0) userId = 1;

    // 比对收集（先不写库）：Matched 项计入本轮通过集，其余红字展示比对原因不写库
    struct CheckResult {
        bool matched = false;  // 是否通过边缘机核对
        QString typeText;   // 入库 / 出库
        QString toolName;
        QString position;
        QString message;    // 比对原因（写入后会被实际结果覆盖）
    };
    QList<CheckResult> results;
    QSet<int> matchedIdx;   // 本轮通过项的索引（全量单据每轮重新核对，权威反映当前实况）
    for (int i = 0; i < items.size(); ++i) {
        const OrderRow& it = items[i];
        const QString typeText = (it.type != QStringLiteral("out"))
            ? QStringLiteral("入库") : QStringLiteral("出库");
        if (it.borrowedOut) {
            // 借出转出库：工具不在柜内，本来就没有可核对的位置，直接视为通过
            matchedIdx.insert(i);
            results.append({true, typeText, it.toolName, it.position,
                            QStringLiteral("借出转出库（免开箱）")});
            continue;
        }
        bool matched = (i < compareItems.size()
                        && compareItems[i].result == ToolService::RecogItemResult::Matched);
        if (matched) {
            matchedIdx.insert(i);
            results.append({true, typeText, it.toolName, it.position, QStringLiteral("比对通过")});
        } else {
            const QString reason = (i < compareItems.size() && !compareItems[i].detail.isEmpty())
                ? compareItems[i].detail
                : QStringLiteral("未通过边缘机核对");
            results.append({false, typeText, it.toolName, it.position, reason});
        }
    }
    // 结果页高度按最坏内容组合一次算好：两处出口共用同一预算，结果表固定高度
    // 保证底部按钮行不会被长清单挤出窗口
    const int extraLabelHeight = (misplaced.isEmpty() ? 0 : kMisplacedLabelHeight)
                               + (stockOutcome.checked ? kStockHintHeight : 0)
                               + kTipLabelHeight;
    const ResultDialogSize dlgSize = calcResultDialogSize(static_cast<int>(results.size()), extraLabelHeight);
    // 全柜核对出现硬差异（库内在库工具柜内已空 / 货位上工具被换 / 柜内多出未登记工具）
    // 说明实际取放与账实对不上：本次不能判"全部成功"，按未全过处理，
    // 走【重新开柜整理】/【按当前实况写库】双出口，并受三轮上限约束。
    // 判定统一走服务层 isRoundFullyPassed，页面与单测共用同一份规则，不会两处漂移。
    const QList<ToolService::RecogStockDiff> hardDiffs = ToolService::hardStockDiffs(stockOutcome);
    const bool hasHardDiff = !hardDiffs.isEmpty();
    const bool allMatched = ToolService::isRoundFullyPassed(matchedIdx.size(), items.size(), stockOutcome);

    // 按指定索引集合写库（全过=全部索引；按实况写库=本轮通过索引）；返回实际写入成功的索引
    auto commitByIndices = [&](const QSet<int>& idxSet) -> QSet<int> {
        ToolService toolSvc;
        CheckoutService checkoutSvc;
        db::RecordDAO recDao;
        QSet<int> okIdx;
        for (int i = 0; i < items.size(); ++i) {
            if (!idxSet.contains(i)) continue;   // 仅写指定项，未过项不写（防脏数据）
            const OrderRow& it = items[i];
            if (it.type != QStringLiteral("out")) {
                QJsonArray positions;
                positions.append(it.posInfo);
                QJsonObject data;
                data["selectedToolId"] = it.toolId;
                data["positions"] = positions;
                data["toolCode"] = it.toolCode;
                if (toolSvc.checkinTool(data)) {
                    QString content = QStringLiteral("入库工具「%1」编号[%2]×1件 位置%3")
                        .arg(it.toolName, it.toolCode, it.position);
                    recDao.insertOperationLog(userId, common::operationTypeToString(common::OperationType::CheckIn), "tool", it.toolCode, content);
                    okIdx.insert(i);
                }
            } else {
                CheckoutItem outItem;
                outItem.mappingId = it.mappingId;
                outItem.toolId = it.toolId;
                outItem.toolCode = it.toolCode;
                outItem.toolName = it.toolName;
                outItem.position = it.position;
                outItem.quantity = 1;
                outItem.reason = QStringLiteral("出入库单出库");
                outItem.fromBorrow = it.borrowedOut;   // 借出转出库：写库时一并结清借用记录
                auto out = checkoutSvc.executeCheckout(userId, {outItem});
                if (out.success) okIdx.insert(i);
            }
        }
        return okIdx;
    };

    // 刷新记录并清空单据，同时重置轮次状态供下一单据使用
    auto finishAndRefresh = [&](const QSet<int>& okIdx) {
        // 记录页签始终刷新（本次可能一条未写，但此前操作可能已写入过）
        m_recordCurrentPage = 1;
        loadCheckinRecords();
        m_outRecordCurrentPage = 1;
        loadCheckoutRecords();
        // 单据表只在确有写入时清空：一项未写时保留单据，便于操作人改单据后重新确认
        if (!okIdx.isEmpty()) {
            clearOrderTable();
        }
        m_orderItems.clear();
        m_currentRound = 1;
        m_roundState = RoundState::Running;
    };

    // 错放项登记（全过与按实况写库两个出口共用同一口径）：
    // 本单入库工具被识别在"非目标货位"上=本单错放，把工具状态改为在库并写错放日志，
    // 但只改 tool_info.status、不动位置映射表——正确位置映射保持原样，也不拿错误位置建新映射；
    // 边缘机判错放但非本单工具的（编号对不回单据行）没有本单 toolId，只写错放日志、不动库存。
    struct MisplacedWriteStat {
        int statusWritten = 0;  // 已把工具状态改为在库的错放数（仅本单错放）
        int logWritten = 0;     // 已写错放操作日志的条数（含本单与非本单）
    };
    auto writeMisplacedRecords = [&]() -> MisplacedWriteStat {
        MisplacedWriteStat stat;
        if (misplaced.isEmpty()) return stat;
        ToolService misplacedSvc;
        db::RecordDAO misplacedDao;
        for (const ToolService::RecogMisplaced& mp : misplaced) {
            // 本单错放：按编号对回本单入库行，取到 toolId 才能改状态
            int rowToolId = 0;
            for (const OrderRow& row : items) {
                if (row.type != QStringLiteral("in")) continue;
                if (row.toolCode != mp.toolCode) continue;
                rowToolId = row.toolId;
                break;
            }
            const bool isOrderItem = (rowToolId > 0 && !mp.expectedPosition.isEmpty());
            // 工具名缺失（识别不出名称）时用编号占位，保证入库记录里能看出是哪件工具
            const QString toolText = mp.toolName.isEmpty() ? mp.toolCode : mp.toolName;
            QString content;
            if (isOrderItem) {
                if (!misplacedSvc.checkinMisplacedTool(rowToolId)) continue;
                content = QStringLiteral("错误入库工具「%1」（应放%2实际在%3，货位映射未改需人工整理）编号[%4]×1件 位置%3")
                    .arg(toolText, mp.expectedPosition, mp.actualPosition, mp.toolCode);
                ++stat.statusWritten;
            } else {
                content = QStringLiteral("错误入库工具「%1」（非本单要入库的工具，实际在%2，库存未改动）编号[%3]×1件 位置%2")
                    .arg(toolText, mp.actualPosition, mp.toolCode);
            }
            misplacedDao.insertOperationLog(userId,
                common::operationTypeToString(common::OperationType::Misplaced),
                QStringLiteral("tool"), mp.toolCode, content);
            ++stat.logWritten;
        }
        return stat;
    };

    // 全柜核对提示行：库内全量在库货位 vs 边缘机实况清单（本单目标货位不参与）
    // 只提示不阻断：异常货位不影响本单写库，但必须让操作人当场看见；
    // 免开箱等没有实况的场景（checked=false）不显示核对行
    auto buildStockHint = [&stockOutcome]() -> QLabel* {
        auto* label = new QLabel();
        label->setWordWrap(true);
        if (stockOutcome.diffs.isEmpty()) {
            label->setText(QStringLiteral("✓ 全柜核对一致：%1 个在库货位与柜内实况相符")
                .arg(stockOutcome.stockCount));
            label->setStyleSheet(QString(
                "" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";"
                "color:#43a047;background:#f1f8f2;border:1px solid #bfe3c6;"
                "border-radius:10px;padding:8px 12px;"));
            return label;
        }
        // 缺失/换工具/来源不明是硬异常置顶；未覆盖只是没法核对，附在最后
        QStringList hardTips;
        int notCovered = 0;
        for (const auto& d : stockOutcome.diffs) {
            switch (d.type) {
            case ToolService::RecogStockDiffType::NotCovered:
                ++notCovered;
                break;
            default:
                hardTips << d.detail;
                break;
            }
        }
        const QString listIssue = ToolService::recognitionListIssue(stockOutcome);
        QString text = listIssue.isEmpty()
            ? QStringLiteral("⚠ 全柜核对发现 %1 处异常（账实不符，需人工确认后再写库）")
                  .arg(stockOutcome.diffs.size())
            : QStringLiteral("⚠ ") + listIssue;
        if (!hardTips.isEmpty()) {
            text += QStringLiteral("\n") + hardTips.join(QStringLiteral("；"));
        }
        if (notCovered > 0) {
            text += QStringLiteral("\n另有 %1 个货位未被识别覆盖，无法核对").arg(notCovered);
        }
        label->setText(text);
        label->setStyleSheet(QString(
            "" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";"
            "color:#d97a1e;background:#fff7e6;border:1px solid #f0c36d;"
            "border-radius:10px;padding:8px 12px;"));
        return label;
    };

    // 结果表构建（written=true 显示实际写入结果，否则显示比对结论）
    auto buildResultTable = [&](bool written, const QSet<int>& okIdx) {
        auto* resultTable = new QTableWidget();
        resultTable->setColumnCount(4);
        resultTable->setHorizontalHeaderLabels({QStringLiteral("类型"), QStringLiteral("工具名称"),
                                                QStringLiteral("位置"), QStringLiteral("检查结果")});
        resultTable->verticalHeader()->setVisible(false);
        resultTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        resultTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        resultTable->setStyleSheet(QString(
            "QTableWidget { border:1px solid #f0f0f0; background:#fff; border-radius:10px; "
            "  " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + "; outline:none; }"
            "QTableWidget::item { padding:6px 10px; border:none; outline:none; }"
            "QHeaderView::section { background:#f8f9fb; color:#666; font-weight:600; " + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + "; padding:8px; border:none; }"
        ));
        resultTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
        resultTable->setColumnWidth(0, 70);
        resultTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        resultTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
        resultTable->setColumnWidth(2, 110);
        resultTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);

        resultTable->setRowCount(results.size());
        for (int i = 0; i < results.size(); ++i) {
            const CheckResult& r = results[i];
            QString displayMsg;
            bool ok = false;
            if (written) {
                if (okIdx.contains(i)) {
                    displayMsg = (r.typeText == QStringLiteral("入库"))
                        ? QStringLiteral("入库成功") : QStringLiteral("出库成功");
                    ok = true;
                } else if (r.matched) {
                    displayMsg = QStringLiteral("写入失败，请重试");
                } else {
                    displayMsg = r.message;
                }
            } else {
                displayMsg = r.matched ? QStringLiteral("比对通过") : r.message;
                ok = r.matched;
            }
            auto* typeItem = new QTableWidgetItem(r.typeText);
            typeItem->setForeground(QColor(r.typeText == QStringLiteral("入库") ? "#43a047" : "#e67e22"));
            typeItem->setTextAlignment(Qt::AlignCenter);
            resultTable->setItem(i, 0, typeItem);
            resultTable->setItem(i, 1, new QTableWidgetItem(r.toolName));
            auto* posItem = new QTableWidgetItem(r.position.isEmpty() ? QStringLiteral("--") : r.position);
            posItem->setTextAlignment(Qt::AlignCenter);
            resultTable->setItem(i, 2, posItem);
            auto* msgItem = new QTableWidgetItem(displayMsg);
            msgItem->setForeground(QColor(ok ? "#43a047" : "#e53935"));
            resultTable->setItem(i, 3, msgItem);
            resultTable->setRowHeight(i, 40);
        }
        // 结果表按窗口可用高度反算固定高度：多余行由表格自身滚动承接，
        // 底部按钮行始终留在窗口内；按像素滚动并接入触屏手势
        resultTable->setFixedHeight(dlgSize.tableHeight);
        FlowDialogs::enableTouchScroll(resultTable);
        return resultTable;
    };

    if (allMatched) {
        // 三轮内全过：一次性整单写入全部单据
        QSet<int> allIdx; for (int i = 0; i < items.size(); ++i) allIdx.insert(i);
        QSet<int> okIdx = commitByIndices(allIdx);
        bool allWriteOk = (okIdx.size() == items.size());
        // 每轮识别写一条操作日志：记录结果与逐项结论
        writeRoundLog(round, items, compareItems, misplaced, allWriteOk);
        m_roundState = allWriteOk ? RoundState::Passed : RoundState::Partial;

        ResultDialog dlg(allWriteOk ? QStringLiteral("出入库完成") : QStringLiteral("出入库检查结果"),
            allWriteOk ? QStringLiteral("✅") : QStringLiteral("⚠️"),
            allWriteOk ? QStringLiteral("全部指令执行成功！")
                       : QStringLiteral("共 %1 项，成功 %2 项，未完成 %3 项")
                             .arg(items.size()).arg(okIdx.size()).arg(items.size() - okIdx.size()),
            allWriteOk ? StyleHelper::successColor() : QStringLiteral("#e67e22"), 14, this);
        dlg.setFixedSize(620, dlgSize.dialogHeight);

        if (!misplaced.isEmpty()) {
            QStringList tips;
            for (const auto& m : misplaced) {
                tips << misplacedText(m);
            }
            const int misplacedCount = tips.size();
            if (tips.size() > 2) {
                tips = tips.mid(0, 2);
                tips << QStringLiteral("另有 %1 处错放，详见本轮操作日志与告警记录").arg(misplacedCount - 2);
            }
            auto* misplacedLabel = new QLabel(QStringLiteral("⚠ 检测到错放：") + tips.join(QStringLiteral("；")));
            misplacedLabel->setWordWrap(true);
            misplacedLabel->setFixedHeight(kMisplacedLabelHeight);
            misplacedLabel->setStyleSheet(QString(
                "" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";"
                "color:#d97a1e;background:#fff7e6;border:1px solid #f0c36d;"
                "border-radius:10px;padding:8px 12px;"));
            dlg.bodyLayout()->addWidget(misplacedLabel);
            // 全过或仍写入了部分记录：本轮识别发现错放，落一条操作告警便于运维追溯
            writeMisplacedAlert(userId, misplaced);
        }
        if (stockOutcome.checked) dlg.bodyLayout()->addWidget(buildStockHint());
        dlg.bodyLayout()->addWidget(buildResultTable(true, okIdx));
        dlg.addFinishButtonRow(QStringLiteral("完成"), StyleHelper::buttonPrimary(), 140);
        // 结果弹窗由核对流程的按钮派发栈触发，先排空本轮派发再 exec，避免压在派发栈上
        BaseDialog::drainEventDispatch();
        dlg.exec();
        // 错放项登记：全过时错放均为非本单工具（本单错放会判未过、进不了全过分支），只写错放日志；
        // 防御场景下若确有本单错放改了状态，同样强提醒人工整理
        const MisplacedWriteStat mpStat = writeMisplacedRecords();
        showMisplacedWriteWarning(this, mpStat.statusWritten);
        finishAndRefresh(okIdx);
        return;
    }

    // 未全过：本轮不写库，按轮次给出出口（文案带当前轮次，操作人一眼知道是第几轮）
    const bool reachedLimit = (round >= maxRounds);
    // 单据项全过、只是全柜有差异：没有可整理的单据项，重开柜无从下手，
    // 改为让操作人核查柜内实物后确认写库
    const bool onlyStockDiff = (matchedIdx.size() == items.size()) && hasHardDiff;

    // 大标题只保留结论与轮次；全柜差异/错放明细由下方提示框与结果表承载。
    // 固定宽度弹窗里 24px 粗体长句会被左右裁切，故一律控制在两行短句内。
    QString summaryText;
    if (reachedLimit) {
        summaryText = QStringLiteral("第 %1 轮仍未全过\n请按当前实况写库").arg(round);
    } else if (onlyStockDiff) {
        summaryText = QStringLiteral("全柜账实不符\n请核对后再写库");
    } else {
        summaryText = QStringLiteral("比对通过 %1 项，未完成 %2 项\n第 %3/%4 轮，请选择后续操作")
                          .arg(matchedIdx.size()).arg(items.size() - matchedIdx.size())
                          .arg(round).arg(maxRounds);
    }
    ResultDialog dlg(QStringLiteral("出入库检查结果"), QStringLiteral("⚠️"), summaryText,
        QStringLiteral("#e67e22"), 14, this);
    dlg.setFixedSize(620, dlgSize.dialogHeight);

    if (!misplaced.isEmpty()) {
        QStringList tips;
        for (const auto& m : misplaced) {
            tips << misplacedText(m);
        }
        const int misplacedCount = tips.size();
        if (tips.size() > 2) {
            tips = tips.mid(0, 2);
            tips << QStringLiteral("另有 %1 处错放，详见本轮操作日志与告警记录").arg(misplacedCount - 2);
        }
        auto* misplacedLabel = new QLabel(QStringLiteral("⚠ 检测到错放：") + tips.join(QStringLiteral("；")));
        misplacedLabel->setWordWrap(true);
        misplacedLabel->setFixedHeight(kMisplacedLabelHeight);
        misplacedLabel->setStyleSheet(QString(
            "" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";"
            "color:#d97a1e;background:#fff7e6;border:1px solid #f0c36d;"
            "border-radius:10px;padding:8px 12px;"));
        dlg.bodyLayout()->addWidget(misplacedLabel);
    }
    if (stockOutcome.checked) dlg.bodyLayout()->addWidget(buildStockHint());
    dlg.bodyLayout()->addWidget(buildResultTable(false, QSet<int>()));

    auto* tipLabel = new QLabel(QStringLiteral("未完成项未写入记录，可重新开柜整理或按当前实况写库"));
    tipLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#999;background:transparent;");
    tipLabel->setAlignment(Qt::AlignCenter);
    dlg.bodyLayout()->addWidget(tipLabel);

    QString action;
    if (round < maxRounds && m_roundState != RoundState::GivenUp && !onlyStockDiff) {
        // 未到上限：双出口（重新开柜整理 / 按当前实况写库），按钮带下一轮轮次
        m_roundState = RoundState::Partial;
        dlg.addTwoButtonsRow(QStringLiteral("重新开柜整理（第 %1/%2 轮）").arg(round + 1).arg(maxRounds),
                             StyleHelper::buttonDefault(),
                             QStringLiteral("按当前实况写库"), StyleHelper::buttonPrimary(), 160);
    } else if (onlyStockDiff) {
        m_roundState = RoundState::Partial;
        dlg.setFinishAction(QStringLiteral("writeNow"));
        dlg.addFinishButtonRow(QStringLiteral("已核查，按当前实况写库"), StyleHelper::buttonPrimary(), 180);
    } else {
        // 已达上限：只给按实况写库（保底，不零写库也不死循环）
        m_roundState = RoundState::GivenUp;
        dlg.setFinishAction(QStringLiteral("writeNow"));
        dlg.addFinishButtonRow(QStringLiteral("按当前实况写库"), StyleHelper::buttonPrimary(), 160);
    }
    // 结果弹窗由核对流程的按钮派发栈触发，先排空本轮派发再 exec，避免压在派发栈上
    BaseDialog::drainEventDispatch();
    dlg.exec();
    action = dlg.clickedAction();

    if (action == QStringLiteral("reopen")) {
        // 本轮整理记录（操作人 / 第几轮 / 待修正项清单），内容按约定写 JSON
        writeRoundLog(m_currentRound, items, compareItems, misplaced, false);
        ++m_currentRound;
        m_roundState = RoundState::Running;
        // 摘要只列失败项（引导用户修正），识别仍按全量单据 m_orderItems 核对
        QList<OrderRow> failedItems;
        for (int i = 0; i < items.size(); ++i) {
            if (!matchedIdx.contains(i)) failedItems.append(items[i]);
        }
        // 再次下发开锁指令（流程图 ⑤→⑥）：开箱成功后再弹摘要弹窗
        m_pendingOpenItems = failedItems;
        m_reopenPending = true;
        emit openRequested();
        return;
    }

    if (action != QStringLiteral("writeNow")) {
        // 用户未明确选择（按 ESC 或直接关窗）：视为放弃本次，不写库
        finishAndRefresh(QSet<int>());
        return;
    }

    // 按当前实况写库（本轮通过项写入，未过项保持原状）
    QSet<int> okIdx = commitByIndices(matchedIdx);

    // 错放项按当前实况登记：本单错放改状态为在库+写错放日志；非本单错放只写日志不动库存
    const MisplacedWriteStat mpStat = writeMisplacedRecords();
    const int misplacedWritten = mpStat.statusWritten;  // 改状态数：驱动强提醒与单据清理

    // 全柜核对发现的 Missing 货位（库内在库、柜内已空=实际被拿走）：信任边缘机实况，
    // 与"按当前实况写库"同一口径，把多出的货位也补记出库，不再"铲除"账实
    QList<ToolService::RecogStockDiff> missingDiffs;
    for (const auto& d : stockOutcome.diffs) {
        if (d.type == ToolService::RecogStockDiffType::Missing) missingDiffs.append(d);
    }
    int missingWritten = 0;
    if (!missingDiffs.isEmpty()) {
        CheckoutService missingCheckout;
        QList<CheckoutItem> missingItems;
        for (const auto& d : missingDiffs) {
            CheckoutItem it;
            it.mappingId  = d.mappingId;
            it.toolId     = d.toolId;
            it.toolCode   = d.toolCode;
            it.toolName   = d.toolName;
            it.position   = d.position;
            it.quantity   = 1;
            it.reason     = QStringLiteral("全柜核对：货位已空、库内为在库工具，按实况补记出库");
            it.fromBorrow = false;
            missingItems.append(it);
        }
        auto mr = missingCheckout.executeCheckout(userId, missingItems);
        if (mr.success) missingWritten = mr.succeeded;
    }

    // 本轮识别发现错放，落一条操作告警；用户放弃或重新开柜整理（零写库）不写
    writeMisplacedAlert(userId, misplaced);
    // 保底轮次同样写日志：结果记 fail，便于事后追溯为何按实况写入
    writeRoundLog(round, items, compareItems, misplaced, false);

    // 预计出库 vs 实际出库 不一致告警：实际拿走的工具多于单据（含按实况补记的货位）
    int expectedOut = 0;
    for (const OrderRow& it : items) if (it.type == QStringLiteral("out")) ++expectedOut;
    int actualOut = 0;
    for (int i : okIdx) if (items[i].type == QStringLiteral("out")) ++actualOut;
    actualOut += missingWritten;
    if (actualOut > expectedOut) {
        const QString mismatchText = QStringLiteral("出库核对不一致：预计出库 %1 件/品种，实际出库 %2 件/品种（含账实不符按实况补记 %3 件），请核查")
            .arg(expectedOut).arg(actualOut).arg(missingWritten);
        AlertService().recordVerifyAlert(userId, 0, mismatchText);
    }

    // 错放项按错误位置写库后强提醒：库已更新，但货位映射未改，必须让操作人当场知晓并人工整理
    showMisplacedWriteWarning(this, misplacedWritten);

    // 零写入必须明确告知，避免操作人误以为已入库；文案按 8 寸屏精简到三行内
    const int expectWrite = matchedIdx.size();
    if (expectWrite == 0 && missingWritten == 0 && misplacedWritten == 0) {
        if (!misplaced.isEmpty()) {
            QStringList misplacedDesc;
            for (const ToolService::RecogMisplaced& mp : misplaced) {
                misplacedDesc << misplacedText(mp);
            }
            MessageDialog::showWarning(this, QStringLiteral("本单未入库"),
                QStringLiteral("检测到错放：%1\n"
                               "错放已写入入库记录；本单工具未入库。\n"
                               "请挪正货位后重新发起。")
                    .arg(misplacedDesc.join(QStringLiteral("；"))));
        } else {
            MessageDialog::showWarning(this, QStringLiteral("本次未写入任何记录"),
                QStringLiteral("没有工具通过核对，未写入记录。\n请整理后重新发起。"));
        }
    } else if (okIdx.size() < expectWrite) {
        MessageDialog::showWarning(this, QStringLiteral("本次未全部写入"),
            QStringLiteral("单据 %1 项，实际写入 %2 项。\n未写入项保持原状，可重新发起。")
                .arg(expectWrite).arg(okIdx.size()));
    }
    // 只要有任何实际写入（单据项/按实况补记的货位/错放项），就清空本次单据，避免重复发起
    QSet<int> writeResult = okIdx;
    if (missingWritten > 0) writeResult.insert(-1);
    if (misplacedWritten > 0) writeResult.insert(-2);
    finishAndRefresh(writeResult);
}

/**
 * @brief 写本轮识别的操作日志（每轮一条，用于追溯"第几轮、哪些项没过"）
 * @param round        当前轮次（从 1 开始）
 * @param items        本轮核对的全量单据
 * @param compareItems 本轮逐项比对结论
 * @param misplaced    本轮错放明细
 * @param allPassed    本轮是否全部通过
 * @return 无。写库失败不影响界面流程
 * @note  内容按约定写 JSON：{round, order[], misplaced[], unknown[], result}；
 *        operation_type 用 checkin_round / checkout_round，与普通出入库记录区分开
 */
void ToolCheckinPage::writeRoundLog(int round, const QList<OrderRow>& items,
                                    const QList<ToolService::RecogCompareItem>& compareItems,
                                    const QList<ToolService::RecogMisplaced>& misplaced,
                                    bool allPassed)
{
    int userId = m_user["userId"].toInt();
    if (userId <= 0) userId = 1;

    // 本单是入库还是出库：出现任一出行即按出库轮次记
    bool isCheckout = false;
    for (const OrderRow& it : items) {
        if (it.type == QStringLiteral("out")) {
            isCheckout = true;
            break;
        }
    }

    QJsonArray orderArr;
    for (int i = 0; i < items.size(); ++i) {
        const bool matched = (i < compareItems.size()
                              && compareItems[i].result == ToolService::RecogItemResult::Matched);
        QJsonObject o;
        o["toolCode"] = items[i].toolCode;
        o["toolName"] = items[i].toolName;
        o["position"] = items[i].position;
        o["type"]     = items[i].type;
        o["result"]   = matched ? QStringLiteral("success") : QStringLiteral("fail");
        o["confidence"] = (i < compareItems.size()) ? compareItems[i].confidence : 0.0;  // 识别置信度（可复核门槛判定）
        if (i < compareItems.size() && !compareItems[i].detail.isEmpty()) {
            o["detail"] = compareItems[i].detail;
        }
        orderArr.append(o);
    }

    QJsonArray misplacedArr;
    for (const auto& m : misplaced) {
        QJsonObject o;
        o["toolCode"]         = m.toolCode;
        o["toolName"]         = m.toolName;
        o["actualPosition"]   = m.actualPosition;
        o["expectedPosition"] = m.expectedPosition;
        misplacedArr.append(o);
    }

    // 未知物品：目标货位上的东西认不出（货位号取单据对应位置）
    QJsonArray unknownArr;
    for (int i = 0; i < compareItems.size(); ++i) {
        if (compareItems[i].result != ToolService::RecogItemResult::UnknownItem) {
            continue;
        }
        QJsonObject o;
        o["position"] = (i < items.size()) ? items[i].position : compareItems[i].position;
        unknownArr.append(o);
    }

    QJsonObject content;
    content["round"]     = round;
    content["order"]     = orderArr;
    content["misplaced"] = misplacedArr;
    content["unknown"]   = unknownArr;
    content["result"]    = allPassed ? QStringLiteral("success") : QStringLiteral("fail");

    db::RecordDAO recDao;
    const QString opType = isCheckout ? common::operationTypeToString(common::OperationType::CheckOutRound)
                                        : common::operationTypeToString(common::OperationType::CheckInRound);
    recDao.insertOperationLog(userId, opType, "tool", QString(),
                               QString::fromUtf8(QJsonDocument(content).toJson(QJsonDocument::Compact)));
}
