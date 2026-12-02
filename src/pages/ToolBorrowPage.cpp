/**
 * @file ToolBorrowPage.cpp
 * @brief 工具借用页面 — 工具选择、借用确认、位置分配
 * @author 袁燕
 */
#include "ToolBorrowPage.h"
#include "ui_ToolBorrowPage.h"
#include <QTableWidget>  // 工具/借用记录表格
#include "components/PaginationBar.h"
#include "utils/StyleHelper.h"
#include "components/DrawerOpeningDialog.h"
#include "components/VerifyAlertDialog.h"
#include "components/ResultDialog.h"
#include "services/BorrowService.h"
#include "common/AppConfig.h"       // 获取本机机组ID
#include "common/Constants.h"       // 分页常量
#include "services/AlertService.h"    // 告警写入
#include "db/ToolDAO.h"            // 查询机组名称和位置映射
#include "components/SoftKeyboard.h"
// 通过BorrowService访问数据
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include "components/MessageDialog.h"
#include <QDateTime>
#include <QScrollArea>
#include <QDebug>
#include <QCheckBox>
#include <QSet>
#include <QTimer>  // 勾选跳页延迟重建，避免信号回调中销毁widget
#include <QFrame>

/**
 * @brief 构造函数，初始化 ToolBorrowPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
ToolBorrowPage::ToolBorrowPage(QWidget* parent) : QWidget(parent), ui(new Ui::ToolBorrowPage) {
    // 静态布局来自ToolBorrowPage.ui（Qt Designer可视化维护）
    ui->setupUi(this);
    setupUI();
}

ToolBorrowPage::~ToolBorrowPage() {
    delete ui;
}

/**
 * @brief
 * @param user 用户对象或用户标识
 */
void ToolBorrowPage::setUser(const QJsonObject& user) {
    m_user = user;
    refresh();
}

/**
 * @brief 构建页面界面：读取 .ui 静态布局并补充动态控件
 */
void ToolBorrowPage::setupUI() {
    // 桥接.ui控件（业务逻辑沿用m_成员，零改动）
    m_tabWidget = ui->tabWidget;
    m_userInfoLabel = ui->userInfoLabel;
    m_groupLabel = ui->groupLabel;
    m_dateLabel = ui->dateLabel;
    m_flowNoDisplay = ui->flowNoDisplay;
    m_returnTimeLabel = ui->returnTimeLabel;
    m_recommendHint = ui->recommendHint;
    m_allToolTable = ui->allToolTable;
    m_toolPaginationBar = ui->toolPaginationBar;
    m_borrowBtn = ui->borrowBtn;
    m_recordTable = ui->recordTable;
    m_recordPaginationBar = ui->recordPaginationBar;

    // 不创建独立的推荐表格，全部工具统一在 m_allToolTable 中显示

    // 日期初始值
    m_dateLabel->setText(QDate::currentDate().toString(SC::DATE_FORMAT));

    // 预计归还时间：从AppConfig读取默认借用期限(小时)，自动计算归还时间
    int defaultPeriodHours = AppConfig::instance().borrowDefaultPeriod();
    if (defaultPeriodHours <= 0) defaultPeriodHours = SC::BORROW_DEFAULT_PERIOD;
    QDateTime returnTime = QDateTime::currentDateTime().addSecs(defaultPeriodHours * 3600);
    m_returnTimeLabel->setText(returnTime.toString(SC::DATE_TIME_FORMAT));

    // 信号槽连接
    connect(m_allToolTable, &QTableWidget::cellClicked, this, &ToolBorrowPage::onToolSelected);
    connect(m_toolPaginationBar, &PaginationBar::prevClicked, this, &ToolBorrowPage::onToolPrevPage);
    connect(m_toolPaginationBar, &PaginationBar::nextClicked, this, &ToolBorrowPage::onToolNextPage);
    connect(m_borrowBtn, &QPushButton::clicked, this, &ToolBorrowPage::onBorrowConfirm);
    connect(m_recordPaginationBar, &PaginationBar::prevClicked, this, &ToolBorrowPage::onRecordPrevPage);
    connect(m_recordPaginationBar, &PaginationBar::nextClicked, this, &ToolBorrowPage::onRecordNextPage);

    // 工具表格列宽策略：选择列固定60px，1-6列拉伸，操作列固定130px
    m_allToolTable->horizontalHeader()->setStretchLastSection(false);
    m_allToolTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    m_allToolTable->setColumnWidth(0, 60);
    for (int col = 1; col < 7; col++) {
        m_allToolTable->horizontalHeader()->setSectionResizeMode(col, QHeaderView::Stretch);
    }
    m_allToolTable->horizontalHeader()->setSectionResizeMode(7, QHeaderView::Fixed);
    m_allToolTable->setColumnWidth(7, 130);
    m_allToolTable->horizontalHeader()->setMinimumSectionSize(50);

    // 记录表格列宽策略：数据列Stretch，操作列Fixed 130px
    m_recordTable->horizontalHeader()->setStretchLastSection(false);
    for (int i = 0; i < 4; i++) {
        m_recordTable->horizontalHeader()->setSectionResizeMode(i, QHeaderView::Stretch);
    }
    m_recordTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Fixed);
    m_recordTable->setColumnWidth(4, 130);
    m_recordTable->horizontalHeader()->setStretchLastSection(false);
    m_recordTable->horizontalHeader()->setMinimumSectionSize(60);

}

/**
 * @brief 刷新页面数据与统计显示
 */
void ToolBorrowPage::refresh() {
    // 切换到本页面时默认显示"借用任务"选项卡
    if (m_tabWidget) m_tabWidget->setCurrentIndex(0);
    // 切换账号时重置所有借用状态，避免残留上个账号的数据
    m_selectedTools.clear();
    m_selectedToolIds.clear();  // QSet同步清空
    m_recommendedToolIds.clear();
    m_flowNo.clear();
    m_toolCurrentPage = 1;
    // 更新顶部信息栏
    m_userInfoLabel->setText(m_user["realName"].toString());
    // 所属机组显示本机机组名
    int groupId = AppConfig::instance().localMachineGroupId();
    if (groupId > 0) {
        db::ToolDAO dao;
        QJsonObject mg = dao.getMachineGroupById(groupId);
        m_groupLabel->setText(mg["groupName"].toString("--"));
    } else {
        m_groupLabel->setText(QStringLiteral("未配置"));
    }
    m_dateLabel->setText(QDate::currentDate().toString(SC::DATE_FORMAT));

    // 流水号在借用确认时生成，默认显示--
    m_flowNoDisplay->setText("--");
    m_recommendHint->setText(QStringLiteral("💡 从下方工具列表选择要借用的工具"));
    m_borrowBtn->setText(QStringLiteral("确认借用(共0件)"));

    loadAllTools();
    loadBorrowRecords();
}

/**
 * @brief 加载全部工具
 */
void ToolBorrowPage::loadAllTools() {
    refreshAllToolTable();
}

/**
 * @brief 勾选跳页时用rebuildToolTableFromCache不查DB，效率高 拆分：查DB+缓存 → rebuildToolTableFromCache（排序+分页+填充） 客户端全量加载+排序+分页，支持已选工具自动跳首页 8列布局 + 库存totalQty/currentQty + 状态列 + 操作列 添加服务端分页 刷新全部工具表格：推荐工具排最前面 + "已添加"标记
 */
void ToolBorrowPage::refreshAllToolTable() {
    // 一次性加载本机组全部在库工具，缓存供后续跳页使用
    BorrowService svc;
    int groupId = AppConfig::instance().localMachineGroupId();
    QJsonObject result = svc.getAllInStockTools(1, SC::PAGE_SIZE_UNLIMITED, groupId);
    m_allToolsCache = result["list"].toArray();
    // 从缓存重建表格（排序+分页+填充行）
    rebuildToolTableFromCache();
}

/**
 * @brief 供勾选/添加按钮跳页使用，O(n)排序效率 从缓存重建工具表格 — 不查DB，仅排序+分页+填充行
 */
void ToolBorrowPage::rebuildToolTableFromCache() {
    // 性能优化：禁用重绘+信号阻塞，避免重建过程中频繁刷新
    m_allToolTable->setUpdatesEnabled(false);
    m_allToolTable->blockSignals(true);
    QJsonArray allList = m_allToolsCache;
    m_toolTotalRecords = allList.size();

    int totalPages = (m_toolTotalRecords + m_toolPageSize - 1) / m_toolPageSize;
    if (totalPages == 0) totalPages = 1;
    if (m_toolCurrentPage > totalPages) m_toolCurrentPage = totalPages;
    if (m_toolCurrentPage < 1) m_toolCurrentPage = 1;
    m_toolPaginationBar->setPageInfo(m_toolCurrentPage, totalPages);
    m_toolPaginationBar->setTotalRecords(m_toolTotalRecords);

    // 排序（推荐→已选→普通）后再分页切片
    QJsonArray sortedList = sortToolsForDisplay(allList);
    int startIdx = (m_toolCurrentPage - 1) * m_toolPageSize;
    int endIdx = qMin(startIdx + m_toolPageSize, sortedList.size());
    QJsonArray list;
    for (int i = startIdx; i < endIdx; ++i) {
        list.append(sortedList[i]);
    }
    m_allToolTable->setRowCount(list.size());

    // 填充当前页数据（已排序+分页后的 list）
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject t = list[i].toObject();
        int toolId = t["toolId"].toInt();  // 用toolId判断推荐
        bool isRecommended = m_recommendedToolIds.contains(toolId);
        populateToolTableRow(i, t, isRecommended);
    }

    refreshBorrowButtonText();

    // 恢复表格重绘和信号
    m_allToolTable->blockSignals(false);
    m_allToolTable->setUpdatesEnabled(true);
}

/**
 * @brief 对工具列表做三类排序：推荐工具 → 用户手动勾选 → 普通未勾选
 * @param allList 全量工具缓存
 * @return 排序后的列表（尚未分页）
 */
QJsonArray ToolBorrowPage::sortToolsForDisplay(const QJsonArray& allList) {
    QJsonArray recommendedList;
    QJsonArray selectedList;     // 用户手动勾选的非推荐工具
    QJsonArray normalList;
    for (int i = 0; i < allList.size(); ++i) {
        QJsonObject t = allList[i].toObject();
        // 选中/推荐标识用toolId（按工具种类）
        int toolId = t["toolId"].toInt();
        bool isRecommended = m_recommendedToolIds.contains(toolId);
        bool isSelected = m_selectedToolIds.contains(toolId);
        if (isRecommended) {
            recommendedList.append(t);
        } else if (isSelected) {
            selectedList.append(t);
        } else {
            normalList.append(t);
        }
    }
    QJsonArray sorted;
    for (const auto& t : recommendedList) sorted.append(t);
    for (const auto& t : selectedList) sorted.append(t);
    for (const auto& t : normalList) sorted.append(t);
    return sorted;
}

/**
 * @brief 渲染工具表格的单个行（含复选框、数量下拉、操作按钮及其信号连接）
 * @param row 行号
 * @param t 该工具的数据对象
 * @param isRecommended 是否为推荐工具（影响底色与徽标）
 */
void ToolBorrowPage::populateToolTableRow(int row, const QJsonObject& t, bool isRecommended) {
    int toolId = t["toolId"].toInt();
    QString toolName = t["toolName"].toString();
    // 按工具种类选中，用toolId，availableQty=可用库存数
    int availableQty = t["availableQty"].toInt();
    QString unit = t["unit"].toString().isEmpty() ? QStringLiteral("件") : t["unit"].toString();
    // 推荐行浅蓝底，与#4da3ff 蓝色主调一致
    QString rowBg = isRecommended ? QStringLiteral("#e6f4ff") : QStringLiteral("white");

    // 判断是否已选中及数量
    bool isSelected = m_selectedToolIds.contains(toolId);
    int savedQty = 1;
    if (isSelected) {
        for (const auto& sel : m_selectedTools) {
            if (sel.toolId == toolId) { savedQty = sel.quantity; break; }
        }
    }

    // Col 0: 选择复选框
    // checkbox选中整体填充蓝色（非边框），圆角4px与StyleHelper::tableCheckBox一致
    auto* checkBox = new QCheckBox();
    checkBox->setStyleSheet(
        "QCheckBox { background: transparent; }"
        "QCheckBox::indicator { width: 22px; height: 22px; border-radius: 4px; "
        "  border: 2px solid #d0d0d0; background: white; }"
        "QCheckBox::indicator:hover { border-color: #4da3ff; }"
        "QCheckBox::indicator:checked { background: #4da3ff; border-color: #4da3ff; }"
    );
    checkBox->setChecked(isSelected);

    // Col 4: 数量下拉框（1/availableQty, 2/availableQty...格式）
    // 数量上限为availableQty（可用位置数）
    auto* qtyCombo = new QComboBox();
    int maxQty = qMax(1, availableQty);
    for (int qty = 1; qty <= maxQty; ++qty) {
        qtyCombo->addItem(QStringLiteral("%1/%2").arg(qty).arg(maxQty), qty);
    }
    qtyCombo->setCurrentIndex(isSelected ? (savedQty - 1) : 0);
    qtyCombo->setStyleSheet(QString(
        "QComboBox{border:1px solid #d9d9d9;border-radius:8px;padding:6px 12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";min-height:36px;min-width:90px;background:white;color:#333;font-weight:500;}"
        "QComboBox:hover{border-color:#4da3ff;}"
        "QComboBox::drop-down{width:24px;border:none;}"
        "QComboBox QAbstractItemView{background:#fff;border:1px solid #d9d9d9;"
        "selection-background-color:#4da3ff;selection-color:#fff;" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";padding:4px;}"
    ));
    // 数量变化时更新选中列表
    connect(qtyCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
        [this, toolId, qtyCombo](int idx) {
            int qty = qtyCombo->itemData(idx).toInt();
            for (auto& sel : m_selectedTools) {
                if (sel.toolId == toolId) { sel.quantity = qty; break; }
            }
            refreshBorrowButtonText();
        });

    // checkbox toggle 回调
    // 按工具种类选中，用toolId
    QString toolCode = t["toolCode"].toString();
    QString position = t["position"].toString();
    connect(checkBox, &QCheckBox::toggled, this, [this, toolId, toolName, toolCode, position, availableQty, qtyCombo](bool checked) {
        int qty = qtyCombo->currentData().toInt();
        if (checked) {
            addSelectedTool(toolId, toolName, toolCode, position, availableQty, qty);
        } else {
            removeSelectedTool(toolId);
        }
    });
    m_allToolTable->setCellWidget(row, 0, checkBox);

    // Col 1: 工具编号
    m_allToolTable->setItem(row, 1, new QTableWidgetItem(t["toolCode"].toString()));

    // Col 2: 工具名称 + 推荐标识
    {
        auto* nameWidget = new QWidget();
        nameWidget->setStyleSheet(QString("background:%1;").arg(rowBg));
        auto* nameLayout = new QHBoxLayout(nameWidget);
        nameLayout->setContentsMargins(4, 0, 4, 0);
        nameLayout->setSpacing(6);
        auto* nameLabel = new QLabel(toolName);
        nameLabel->setStyleSheet(StyleHelper::textStyle(StyleHelper::Token::FontLabel, StyleHelper::textColor(), 600));
        nameLayout->addWidget(nameLabel);
        if (isRecommended) {
            auto* badge = new QLabel(QStringLiteral("推荐"));
            badge->setStyleSheet(
                "background:#4da3ff;color:#fff;font-size:11px;"
                "padding:3px 10px;border-radius:6px;font-weight:600;"
            );
            nameLayout->addWidget(badge);
        }
        nameLayout->addStretch();
        m_allToolTable->setCellWidget(row, 2, nameWidget);
    }

    // Col 3: 规格
    m_allToolTable->setItem(row, 3, new QTableWidgetItem(t["spec"].toString()));

    // Col 4: 数量（QComboBox 已创建）
    m_allToolTable->setCellWidget(row, 4, qtyCombo);

    // Col 5: 单位
    m_allToolTable->setItem(row, 5, new QTableWidgetItem(unit));

    // Col 6: 状态
    {
        auto* statusItem = new QTableWidgetItem(SC::toolStatusText(SC::TOOL_IN_STOCK));
        statusItem->setForeground(QColor(SC::toolStatusColor(SC::TOOL_IN_STOCK)));
        QFont f = statusItem->font();
        f.setBold(true);
        statusItem->setFont(f);
        m_allToolTable->setItem(row, 6, statusItem);
    }

    // 推荐工具行高亮
    if (isRecommended) {
        for (int col = 0; col < 8; col++) {
            auto* item = m_allToolTable->item(row, col);
            if (item) item->setBackground(QColor(rowBg));
        }
    }

    // Col 7: 操作按钮 — 配色与人员管理蓝色 #4da3ff一致，缩小尺寸
    {
        QPushButton* opBtn;
        if (isSelected) {
            // 已添加：浅蓝底+蓝字
            opBtn = new QPushButton(QStringLiteral("✓ 已添加"));
            opBtn->setEnabled(false);
            opBtn->setStyleSheet(
                "QPushButton{background:#e6f4ff;color:#4da3ff;border:1px solid #91caff;"
                "border-radius:6px;" + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + ";font-weight:600;padding:5px 12px;}"
                "QPushButton:disabled{color:#91caff;}"
            );
        } else {
            // 添加：纯蓝实底
            opBtn = new QPushButton(QStringLiteral("＋ 添加"));
            opBtn->setCursor(Qt::PointingHandCursor);
            opBtn->setStyleSheet(
                "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:6px;"
                "" + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + ";font-weight:600;padding:5px 12px;}"
                "QPushButton:hover{background:#3d8ae0;}"
                "QPushButton:pressed{background:#2e7ad6;}"
            );
            connect(opBtn, &QPushButton::clicked, this, [this, toolId, toolName, toolCode, position, availableQty, qtyCombo](bool) {
                int qty = qtyCombo->currentData().toInt();
                addSelectedTool(toolId, toolName, toolCode, position, availableQty, qty);
            });
        }
        opBtn->setMinimumHeight(StyleHelper::Token::ControlHeightCompactInput);
        m_allToolTable->setCellWidget(row, 7, opBtn);
    }

    // 行高加大到64px，确保操作按钮完整显示
    m_allToolTable->setRowHeight(row, 64);
}

/**
 * @brief 已选工具总件数（所有选中工具 quantity 之和）
 * @return 选中工具 quantity 之和，未选任何工具时返回 0
 */
int ToolBorrowPage::totalSelectedQty() const {
    int total = 0;
    for (const auto& s : m_selectedTools) total += s.quantity;
    return total;
}

/**
 * @brief 同步底部"确认借用(共N件)"按钮文案
 */
void ToolBorrowPage::refreshBorrowButtonText() {
    m_borrowBtn->setText(QStringLiteral("确认借用(共%1件)").arg(totalSelectedQty()));
}

/**
 * @brief 加入或更新一个已选工具，并触发跳页重建
 * @param toolId 工具种类ID
 * @param toolName 工具名称（展示用）
 * @param toolCode 工具编号（写入用）
 * @param position 存放位置（写入用）
 * @param stock 可用库存数
 * @param qty 本次选择的借用数量
 */
void ToolBorrowPage::addSelectedTool(int toolId, const QString& toolName, const QString& toolCode,
                                     const QString& position, int stock, int qty) {
    m_selectedToolIds.insert(toolId);
    bool found = false;
    for (auto& sel : m_selectedTools) {
        if (sel.toolId == toolId) {
            sel.quantity = qty;
            sel.stock = stock;
            sel.toolName = toolName;
            sel.toolCode = toolCode;
            sel.position = position;
            found = true;
            break;
        }
    }
    if (!found) {
        SelectedToolInfo info;
        info.toolId = toolId;
        info.toolName = toolName;
        info.toolCode = toolCode;
        info.position = position;
        info.stock = stock;
        info.quantity = qty;
        m_selectedTools.append(info);
    }
    // 恢复跳首页：已选工具排序靠前，跳到第一页可见
    // 用QTimer延迟执行，避免在信号回调中同步销毁发出信号的widget
    refreshBorrowButtonText();
    m_toolCurrentPage = 1;
    QTimer::singleShot(0, this, [this]() { rebuildToolTableFromCache(); });
}

/**
 * @brief 移出一个已选工具，并触发跳页重建
 * @param toolId 要移除的已选工具编号
 */
void ToolBorrowPage::removeSelectedTool(int toolId) {
    m_selectedToolIds.remove(toolId);
    m_selectedTools.erase(
        std::remove_if(m_selectedTools.begin(), m_selectedTools.end(),
            [toolId](const SelectedToolInfo& s) { return s.toolId == toolId; }),
        m_selectedTools.end());
    refreshBorrowButtonText();
    m_toolCurrentPage = 1;
    QTimer::singleShot(0, this, [this]() { rebuildToolTableFromCache(); });
}

/**
 * @brief 加载借用记录
 */
void ToolBorrowPage::loadBorrowRecords() {
    // 显示所有位置的借用记录（不限当前用户）
    BorrowService svc;
    QJsonObject result = svc.getAllRecords(m_recordCurrentPage, m_recordPageSize);
    QJsonArray records = result["list"].toArray();
    m_recordTotalRecords = result["total"].toInt();

    // 更新分页信息
    int totalPages = (m_recordTotalRecords + m_recordPageSize - 1) / m_recordPageSize;
    m_recordPaginationBar->setPageInfo(m_recordCurrentPage, totalPages);
    m_recordPaginationBar->setTotalRecords(m_recordTotalRecords);

    m_recordTable->setRowCount(records.size());
    for (int i = 0; i < records.size(); ++i) {
        QJsonObject r = records[i].toObject();
        m_recordTable->setItem(i, 0, new QTableWidgetItem(r["borrowTime"].toString()));
        m_recordTable->setItem(i, 1, new QTableWidgetItem(r["toolName"].toString()));
        // 借用数量为位置（以借用位置维度显示）
        // 位置格式A-01-01，空值显示--，同一工具可多位置借用（每条记录对应一个位置）
        QString posDisplay = r["position"].toString();
        auto* posItem = new QTableWidgetItem(posDisplay.isEmpty() ? QStringLiteral("--") : posDisplay);
        posItem->setTextAlignment(Qt::AlignCenter);
        m_recordTable->setItem(i, 2, posItem);
        QString status = r["status"].toString();
        // 状态英文转中文显示
        QString statusText;
        QColor statusColor;
        if (status == SC::RECORD_BORROWING || status == QStringLiteral("借用中")) {
            statusText = QStringLiteral("借用中");
            statusColor = QColor("#fa8c16");  // 橙色
        } else if (status == SC::RECORD_RETURNED || status == QStringLiteral("已归还")) {
            statusText = QStringLiteral("已归还");
            statusColor = QColor("#52c41a");  // 绿色
        } else if (status == SC::RECORD_OVERDUE || status == QStringLiteral("已逾期")) {
            statusText = QStringLiteral("已逾期");
            statusColor = QColor("#f5222d");  // 红色
        } else {
            statusText = status.isEmpty() ? QStringLiteral("--") : status;
            statusColor = QColor("#8c8c8c");  // 灰色
        }
        auto* statusItem = new QTableWidgetItem(statusText);
        statusItem->setForeground(statusColor);
        QFont statusFont = statusItem->font();
        statusFont.setBold(true);
        statusItem->setFont(statusFont);
        m_recordTable->setItem(i, 3, statusItem);
        // 操作按钮（与UserManagementPage实色块风格 64x36一致）
        // 已归还状态按钮灰色禁用，其他状态点击跳转归还页面
        bool isReturned = (status == SC::RECORD_RETURNED || status == QStringLiteral("已归还"));
        auto* returnBtn = new QPushButton(QStringLiteral("归还"));
        returnBtn->setFixedSize(64, 36);
        if (isReturned) {
            // 已归还：灰色禁用
            returnBtn->setEnabled(false);
            returnBtn->setStyleSheet(
                "QPushButton{background:#d9d9d9;color:#bfbfbf;border:none;border-radius:8px;"
                "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
                "QPushButton:disabled{background:#d9d9d9;color:#bfbfbf;}"
            );
        } else {
            // 借用中/已逾期：蓝色(#4da3ff)，点击跳转归还页面并自动选中对应工具
            // 颜色与人员管理编辑按钮#4da3ff一致
            returnBtn->setStyleSheet(
                "QPushButton{background:#4da3ff;color:white;border:none;border-radius:8px;"
                "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
                "QPushButton:hover{background:#3d8ae0;}"
                "QPushButton:pressed{background:#2e7ad6;}"
            );
            returnBtn->setCursor(Qt::PointingHandCursor);
            int recordId = r["recordId"].toInt();
            connect(returnBtn, &QPushButton::clicked, this, [this, recordId] {
                emit returnRequested(recordId);  // 跳转工具归还页面并传recordId
            });
        }
        m_recordTable->setCellWidget(i, 4, returnBtn);
        m_recordTable->setRowHeight(i, 64);  // 行高64px，36px按钮+8px边距完整显示
    }
}

/**
 * @brief
 * @param row 表格行号（从 0 开始）
 * @param col 表格列号（从 0 开始）
 */
void ToolBorrowPage::onToolSelected(int row, int col) {
    // 由checkbox处理选择
}

/**
 * @brief 全部工具表分页
 */
void ToolBorrowPage::onToolPrevPage() {
    if (m_toolCurrentPage > 1) {
        m_toolCurrentPage--;
        refreshAllToolTable();
    }
}

/**
 * @brief 处理页面
 */
void ToolBorrowPage::onToolNextPage() {
    int totalPages = (m_toolTotalRecords + m_toolPageSize - 1) / m_toolPageSize;
    if (m_toolCurrentPage < totalPages) {
        m_toolCurrentPage++;
        refreshAllToolTable();
    }
}

/**
 * @brief 借用记录表分页
 */
void ToolBorrowPage::onRecordPrevPage() {
    if (m_recordCurrentPage > 1) {
        m_recordCurrentPage--;
        loadBorrowRecords();
    }
}

/**
 * @brief 处理页面
 */
void ToolBorrowPage::onRecordNextPage() {
    int totalPages = (m_recordTotalRecords + m_recordPageSize - 1) / m_recordPageSize;
    if (m_recordCurrentPage < totalPages) {
        m_recordCurrentPage++;
        loadBorrowRecords();
    }
}
