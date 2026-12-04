/**
 * @file ToolDetailDialog.cpp
 * @brief 工具详情对话框实现：全屏表格 + 状态与机组表头筛选
 * @author 袁燕
 */
#include "ToolDetailDialog.h"
#include "components/TableHeaderFilter.h"
#include "components/FilterHeaderView.h"
#include "db/ToolDAO.h"
#include "db/RecordDAO.h"
#include "common/Constants.h"
#include "common/ToolStatus.h"
#include "common/StatusValues.h"
#include "utils/StyleHelper.h"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QJsonArray>

/**
 * @brief 构造工具详情对话框：装配界面、加载数据并注册自绘表头筛选
 * @param parent 父窗口
 * @param machineGroupId 本机机组ID，大于0时只显示该机组工具
 * @param user 当前登录用户，保留供后续权限扩展
 */
ToolDetailDialog::ToolDetailDialog(QWidget* parent, int machineGroupId, const QJsonObject& user)
    : QDialog(parent), m_machineGroupId(machineGroupId), m_user(user) {
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setStyleSheet(QStringLiteral("QDialog { background:%1; }").arg(StyleHelper::whiteColor()));
    buildUi();
    loadTools();
    setupHeaderFilters();
}

/**
 * @brief 构建标题栏与七列工具明细表格
 */
void ToolDetailDialog::buildUi() {
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* header = new QWidget();
    header->setFixedHeight(68);
    header->setStyleSheet(QStringLiteral("background:%1;").arg(StyleHelper::textColor()));
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(28, 0, 20, 0);

    auto* titleLabel = new QLabel(QStringLiteral("工具详情"));
    titleLabel->setStyleSheet(
        QStringLiteral("color:%1; background:transparent; font-weight:bold; ")
            .arg(StyleHelper::whiteColor())
        + StyleHelper::fontSize(StyleHelper::Token::FontDisplay));
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();

    auto* closeButton = new QPushButton(QStringLiteral("关 闭"));
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setFixedSize(120, StyleHelper::Token::ControlHeightTouch);
    closeButton->setStyleSheet(
        QStringLiteral("QPushButton { background:transparent; color:%1; border:2px solid %2; ")
            .arg(StyleHelper::whiteColor(), StyleHelper::borderColor())
        + StyleHelper::radius(StyleHelper::Token::RadiusMedium)
        + StyleHelper::fontSize(StyleHelper::Token::FontTitle)
        + QStringLiteral("font-weight:600; }"
            "QPushButton:hover { background:%3; border-color:%3; }"
            "QPushButton:pressed { background:%4; }")
            .arg(StyleHelper::primaryColor(), StyleHelper::primaryPressed()));
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    headerLayout->addWidget(closeButton);
    mainLayout->addWidget(header);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({
        QStringLiteral("空军编号"), QStringLiteral("名称"), QStringLiteral("规格型号"),
        QStringLiteral("机组"), QStringLiteral("位置"), QStringLiteral("状态"), QStringLiteral("借用人")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->setStyleSheet(StyleHelper::listTableStyle());
    // 用自绘筛选三角的自定义表头替换默认表头，后续列宽设置作用于新表头
    m_filterHeader = new FilterHeaderView(m_table);
    m_table->setHorizontalHeader(m_filterHeader);
    QHeaderView* tableHeader = m_table->horizontalHeader();
    tableHeader->setStretchLastSection(false);
    tableHeader->setMinimumSectionSize(56);
    tableHeader->setSectionResizeMode(0, QHeaderView::Fixed);
    m_table->setColumnWidth(0, 120);
    for (int col = 1; col <= 3; ++col) {
        tableHeader->setSectionResizeMode(col, QHeaderView::Stretch);
    }
    tableHeader->setSectionResizeMode(4, QHeaderView::Fixed);
    m_table->setColumnWidth(4, 110);
    tableHeader->setSectionResizeMode(5, QHeaderView::Fixed);
    m_table->setColumnWidth(5, 90);
    tableHeader->setSectionResizeMode(6, QHeaderView::Fixed);
    m_table->setColumnWidth(6, 110);
    mainLayout->addWidget(m_table, 1);
}

/**
 * @brief 一次查询本机组全部工具并填充表格，借用人取最近借用记录
 */
void ToolDetailDialog::loadTools() {
    db::ToolDAO toolDao;
    QString groupName;
    if (m_machineGroupId > 0) {
        groupName = toolDao.getMachineGroupById(m_machineGroupId).value(QStringLiteral("groupName")).toString();
    }
    const QList<ToolInfo> tools = toolDao.findAllTools(
        1, SC::PAGE_SIZE_UNLIMITED, QString(), QString(), QString(), QString(), groupName);

    db::RecordDAO recordDao;
    m_rows.clear();
    m_table->setRowCount(tools.size());
    for (int i = 0; i < tools.size(); ++i) {
        const ToolInfo& tool = tools.at(i);

        // 有飞机号与序号时显示拼接值，否则显示空军编号（tool_code）
        QString airNo = tool.aircraftNo + tool.serialNo;
        if (airNo.isEmpty()) {
            airNo = tool.toolCode;
        }
        m_table->setItem(i, 0, new QTableWidgetItem(airNo));
        m_table->setItem(i, 1, new QTableWidgetItem(tool.toolName));
        m_table->setItem(i, 2, new QTableWidgetItem(tool.spec));

        const QString group = tool.machineGroupName.isEmpty()
                              ? QStringLiteral("未分配") : tool.machineGroupName;
        m_table->setItem(i, 3, new QTableWidgetItem(group));

        const QString posDisplay = StyleHelper::formatPosition(
            tool.cabinetName, tool.layer, tool.position);
        auto* posItem = new QTableWidgetItem(posDisplay);
        posItem->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(i, 4, posItem);

        // 基础状态文案与配色统一取公共映射；报损/送检按借用用途调整子状态
        const common::ToolStatus status = common::toToolStatus(tool.status);
        QString statusText = common::toolStatusText(status);
        QString statusColor = common::toolStatusColor(status);
        QString borrower;
        if (status == common::ToolStatus::Borrowed) {
            const QJsonArray records = recordDao.findByToolId(tool.toolId, 1);
            if (!records.isEmpty()) {
                const QJsonObject record = records.at(0).toObject();
                const QString purpose = record.value(QStringLiteral("purposeType")).toString();
                borrower = record.value(QStringLiteral("userName")).toString();
                if (purpose == SC::PURPOSE_DAMAGE) {
                    statusText = QStringLiteral("报损");
                    statusColor = StyleHelper::dangerColor();
                } else if (purpose == SC::PURPOSE_QUALITY) {
                    statusText = QStringLiteral("送检");
                    statusColor = StyleHelper::primaryColor();
                }
            }
        }
        auto* statusLabel = new QLabel(statusText);
        statusLabel->setAlignment(Qt::AlignCenter);
        statusLabel->setFixedSize(64, 28);
        statusLabel->setStyleSheet(
            QStringLiteral("QLabel{background:%1;color:%2;")
                .arg(statusColor, StyleHelper::whiteColor())
            + StyleHelper::radius(StyleHelper::Token::RadiusSmall)
            + StyleHelper::fontSize(StyleHelper::Token::FontSmall)
            + QStringLiteral("font-weight:600;}"));
        m_table->setCellWidget(i, 5, statusLabel);

        const QString borrowerText = (status == common::ToolStatus::Borrowed && !borrower.isEmpty())
                                     ? borrower : QStringLiteral("--");
        auto* borrowerItem = new QTableWidgetItem(borrowerText);
        borrowerItem->setTextAlignment(Qt::AlignCenter);
        m_table->setItem(i, 6, borrowerItem);
        m_table->setRowHeight(i, StyleHelper::Token::ControlHeightTouch);

        m_rows.append(RowEntry{airNo, group, statusText,
                               status == common::ToolStatus::Borrowed});
    }
}

/**
 * @brief 注册状态列与机组列的筛选控制器到自绘表头，选项从表格数据去重生成
 */
void ToolDetailDialog::setupHeaderFilters() {
    QStringList statusOptions;
    QStringList groupOptions;
    for (const RowEntry& row : m_rows) {
        if (!statusOptions.contains(row.status)) statusOptions.append(row.status);
        if (!groupOptions.contains(row.groupName)) groupOptions.append(row.groupName);
    }
    statusOptions.sort(Qt::CaseInsensitive);
    groupOptions.sort(Qt::CaseInsensitive);

    m_statusFilter = new TableHeaderFilter(QStringLiteral("状态"), m_table, true);
    m_statusFilter->setOptions(statusOptions);
    connect(m_statusFilter, &TableHeaderFilter::selectionChanged,
            this, &ToolDetailDialog::applyFilters);

    m_groupFilter = new TableHeaderFilter(QStringLiteral("机组"), m_table, false);
    m_groupFilter->setOptions(groupOptions);
    connect(m_groupFilter, &TableHeaderFilter::selectionChanged,
            this, &ToolDetailDialog::applyFilters);

    // 注册到自绘表头：由表头绘制三角并弹出筛选，控制器自身隐藏
    m_filterHeader->setFilterColumn(3, m_groupFilter);
    m_filterHeader->setFilterColumn(5, m_statusFilter);
    m_groupFilter->hide();
    m_statusFilter->hide();
}

/**
 * @brief 按状态与机组筛选条件隐藏不匹配的行，空条件表示不过滤
 */
void ToolDetailDialog::applyFilters() {
    const QStringList statuses = m_statusFilter ? m_statusFilter->selected() : QStringList();
    const QStringList groups = m_groupFilter ? m_groupFilter->selected() : QStringList();
    for (int i = 0; i < m_rows.size(); ++i) {
        const RowEntry& row = m_rows.at(i);
        // 筛选「已借出」时把报损/送检子状态一并纳入，与工具状态大类口径一致
        const QString borrowedText = common::toolStatusText(common::ToolStatus::Borrowed);
        const bool statusOk = statuses.isEmpty()
            || statuses.contains(row.status)
            || (statuses.contains(borrowedText) && row.borrowed);
        const bool groupOk = groups.isEmpty() || groups.contains(row.groupName);
        m_table->setRowHidden(i, !(statusOk && groupOk));
    }
}
