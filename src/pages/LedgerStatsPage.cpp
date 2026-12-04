/**
 * @file LedgerStatsPage.cpp
 * @brief 导入导出页面实现 - UI与逻辑分离：静态布局在LedgerStatsPage.ui，本文件只含动态构建与业务逻辑
 * @author 袁燕
 */
#include "LedgerStatsPage.h"
#include "ui_LedgerStatsPage.h"
#include <QTableWidget>  // 统计明细表格
#include "BatchImportDialog.h"  // 人员批量导入对话框
#include "ToolImportDialog.h"  // 工具导入对话框
#include "utils/StyleHelper.h"
#include "services/SettingService.h"
#include "components/TableHeaderFilter.h"  // 分类列表头单选筛选
#include "components/FilterHeaderView.h"   // 自绘筛选三角的表头视图
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QSpacerItem>
#include <QHeaderView>
#include <QFrame>
#include <QTimer>
#include <QVariantMap>
#include "components/MessageDialog.h"
#include "common/DiskSpaceGuard.h"  // 导出前磁盘容量保护
#include <QFile>
#include <QTextStream>
#include <QDir>
#include <QStandardPaths>
#include <QDateTime>
#ifdef Q_OS_WIN
#include <windows.h>
#endif
#include <QDebug>

/**
 * @brief 构造函数，初始化 LedgerStatsPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
LedgerStatsPage::LedgerStatsPage(QWidget* parent) : QWidget(parent), ui(new Ui::LedgerStatsPage) {
    ui->setupUi(this);  // 静态布局来自LedgerStatsPage.ui（Qt Designer可视化维护）
    setupUI();          // 动态部分：统计卡片、筛选组件、信号槽连接
}

LedgerStatsPage::~LedgerStatsPage() {
    delete ui;
}

/**
 * @brief 构建页面界面：读取 .ui 静态布局并补充动态控件
 */
void LedgerStatsPage::setupUI() {
    // 桥接.ui控件至业务成员
    m_exportDataBtn = ui->exportDataBtn;
    m_categoryTable = ui->categoryTable;
    // 用自绘筛选三角的自定义表头替换分类表默认表头
    m_filterHeader = new FilterHeaderView(m_categoryTable);
    m_categoryTable->setHorizontalHeader(m_filterHeader);
    connect(m_exportDataBtn, &QPushButton::clicked, this, &LedgerStatsPage::onExportData);

    // 人员批量导入：模板下载 → Excel上传 → 校验 → 批量入库；
    // 对话框内部自带成功/失败反馈，用户列表回到人员管理页时随页面刷新自动更新
    connect(ui->importUserBtn, &QPushButton::clicked, this, [this]() {
        BatchImportDialog dlg(this);
        dlg.exec();
    });

    // 工具导入：弹出与人员导入一致的界面框架，导入规则确定后再补文件解析与入库
    connect(ui->importToolBtn, &QPushButton::clicked, this, [this]() {
        ToolImportDialog dlg(this);
        dlg.exec();
    });

    // 统计卡片行（卡片挂载数字滚动动画属性，运行时构建）
    auto createCard = [&](const QString& labelText, QLabel*& valLabel, const QString& color) -> QWidget* {
        auto* card = new QWidget();
        card->setStyleSheet("background:white;border-radius:14px;border:none;");
        card->setMinimumHeight(100);
        auto* cl = new QVBoxLayout(card);
        cl->setContentsMargins(20, 14, 20, 14);
        cl->setSpacing(6);
        auto* ll = new QLabel(labelText);
        ll->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";color:%1;background:transparent;").arg(StyleHelper::textSecondary()));
        valLabel = new QLabel("--");
        valLabel->setStyleSheet(QString("font-size:28px;font-weight:bold;color:%1;background:transparent;").arg(color));
        cl->addWidget(ll);
        cl->addWidget(valLabel);
        // 初始化数字滚动动画属性
        QVariantMap animData;
        animData["targetValue"] = 0;
        animData["currentValue"] = 0;
        animData["steps"] = 0;
        animData["maxSteps"] = 20;
        card->setProperty("animData", animData);
        return card;
    };

    ui->cardsLayout->addWidget(createCard(QStringLiteral("总借用次数"), m_totalBorrowLabel, StyleHelper::primaryColor()));
    ui->cardsLayout->addWidget(createCard(QStringLiteral("总归还次数"), m_totalReturnLabel, StyleHelper::successColor()));
    ui->cardsLayout->addWidget(createCard(QStringLiteral("当前借用中"), m_currentBorrowedLabel, StyleHelper::warningColor()));
    ui->cardsLayout->addWidget(createCard(QStringLiteral("逾期未还"), m_overdueLabel, StyleHelper::dangerColor()));

    // 统计周期筛选由分类列表头的单选按钮承担，随分类表一并存在于本页
    setupHeaderFilter();

    // 导入导出页只显示标题栏与导入/导出按钮，统计控件保留但不显示
    ui->cardsContainer->setVisible(false);   // 统计卡片行（总借用/归还/借用中/逾期）
    ui->catTitle->setVisible(false);         // "工具分类统计"标题
    ui->categoryTable->setVisible(false);    // 工具分类统计表（整表隐藏，统计周期筛选入口随表不可见）

    // ── 3个功能按钮：尺寸、样式与首页菜单卡片一致，整体在页面居中 ──
    // 从标题栏移除按钮（标题栏仅留"导入导出"标题），按钮居中排布于下方网格
    ui->titleBar->removeWidget(ui->importUserBtn);
    ui->titleBar->removeWidget(ui->importToolBtn);
    ui->titleBar->removeWidget(ui->exportDataBtn);

    // 图标在上、文字在下，与首页菜单卡片视觉一致
    ui->importUserBtn->setText(QStringLiteral("👥\n人员批量导入"));
    ui->importToolBtn->setText(QStringLiteral("🔧\n工具导入"));
    ui->exportDataBtn->setText(QStringLiteral("📤\n导出数据"));

    // 1行3列网格，列间距24，整体水平居中
    auto* grid = new QGridLayout();
    grid->setSpacing(24);
    grid->setContentsMargins(0, 0, 0, 0);
    grid->addWidget(ui->importUserBtn, 0, 0);
    grid->addWidget(ui->importToolBtn, 0, 1);
    grid->addWidget(ui->exportDataBtn, 0, 2);

    auto* centerWrap = new QWidget(this);
    auto* ch = new QHBoxLayout(centerWrap);
    ch->setContentsMargins(0, 0, 0, 0);
    ch->addStretch(1);
    ch->addLayout(grid);
    ch->addStretch(1);

    // 插入主布局：上下弹性 spacer 将按钮组垂直居中
    auto* ml = ui->mainLayout;
    ml->insertItem(1, new QSpacerItem(20, 40, QSizePolicy::Minimum, QSizePolicy::Expanding));
    ml->insertWidget(2, centerWrap);
    ml->insertItem(3, new QSpacerItem(20, 40, QSizePolicy::Minimum, QSizePolicy::Expanding));

    // 应用与首页一致的卡片尺寸（窗口尺寸变化时由 resizeEvent 自适应）
    updateExportButtonSize();
}

/**
 * @brief 注册统计周期单选筛选控制器到分类表自绘表头，控制器隐藏后仅作为弹窗入口
 * @details 表头文字由表格自身绘制，筛选控制器只提供下拉选项；选项为本月、本季度、本年度、全部
 */
void LedgerStatsPage::setupHeaderFilter() {
    m_periodHeader = new TableHeaderFilter(QStringLiteral("分类"), m_categoryTable, true);
    m_periodHeader->setObjectName(QStringLiteral("periodHeaderFilter"));
    m_periodHeader->setOptions({QStringLiteral("本月"), QStringLiteral("本季度"), QStringLiteral("本年度"), QStringLiteral("全部")});
    m_periodHeader->setSelected(QStringList{ m_periodValue });
    connect(m_periodHeader, &TableHeaderFilter::selectionChanged, this,
            [this](const QStringList& selected) {
                m_periodValue = selected.isEmpty() ? QStringLiteral("全部") : selected.first();
                loadStats();
            });
    // 注册到自绘表头：由表头绘制三角并弹出筛选，控制器自身隐藏
    m_filterHeader->setFilterColumn(0, m_periodHeader);
    m_periodHeader->hide();
}

/**
 * @brief 按首页菜单卡片尺寸重算导入/导出按钮大小
 */
void LedgerStatsPage::updateExportButtonSize()
{
    // 与首页菜单卡片一致：3列、左右边距60、列间距24，约束[150,240]，保持240:225比例
    constexpr int columns = 3, sideMargin = 60, spacing = 24;
    const int available = qMax(0, this->width() - sideMargin * 2 - spacing * (columns - 1));
    const int w = qBound(150, available / columns, 240);
    const int h = qRound(w * 225.0 / 240.0);

    const QString qss = QString(
        "QPushButton { background:%1; border:1px solid #e8ecf1; border-radius:%2px;"
        "  font-size:26px; font-weight:700; color:%3;"
        "  min-width:%4px; max-width:%4px; min-height:%5px; max-height:%5px; }"
        "QPushButton:hover { border-color:%6; background:#f8fbff; }"
        "QPushButton:pressed { background:#e8f2ff; }"
    ).arg(StyleHelper::whiteColor())
     .arg(StyleHelper::Token::RadiusLarge)
     .arg(StyleHelper::textColor())
     .arg(w).arg(h)
     .arg(StyleHelper::primaryColor());

    for (auto* b : { ui->importUserBtn, ui->importToolBtn, ui->exportDataBtn }) {
        b->setStyleSheet(qss);
        b->setFixedSize(w, h);
    }
}

/**
 * @brief LedgerStatsPage::resizeEvent 的业务实现
 * @param event 事件对象，由 Qt 事件系统传入
 */
void LedgerStatsPage::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (!ui) return;
    updateExportButtonSize();
}

/**
 * @brief 刷新页面数据与统计显示
 */
void LedgerStatsPage::refresh() { loadStats(); }

/**
 * @brief 加载统计
 */
void LedgerStatsPage::loadStats() {
    SettingService svc;
    QJsonObject stats = svc.getLedgerStats();

    // 数字滚动动画，统计卡片统一风格
    setStatValue(m_totalBorrowLabel, stats["totalBorrows"].toInt());
    setStatValue(m_totalReturnLabel, stats["totalReturns"].toInt());
    setStatValue(m_currentBorrowedLabel, stats["currentBorrowed"].toInt());
    setStatValue(m_overdueLabel, stats["overdueCount"].toInt());

    // 分类统计
    QJsonArray categoryStats = stats["categoryStats"].toArray();
    m_categoryTable->setRowCount(categoryStats.size());
    for (int i = 0; i < categoryStats.size(); ++i) {
        QJsonObject cs = categoryStats[i].toObject();
        m_categoryTable->setItem(i, 0, new QTableWidgetItem(cs["category"].toString()));
        m_categoryTable->setItem(i, 1, new QTableWidgetItem(QString::number(cs["totalCount"].toInt())));
        m_categoryTable->setItem(i, 2, new QTableWidgetItem(QString::number(cs["borrowedCount"].toInt())));
        m_categoryTable->setItem(i, 3, new QTableWidgetItem(QString::number(cs["availableCount"].toInt())));
    }

}

/**
 * @brief 导出业务复核视图全部数据为CSV文件，保存到桌面
 */
void LedgerStatsPage::onExportData() {
    SettingService svc;
    QJsonArray rows = svc.getOperationReviewData();
    if (rows.isEmpty()) {
        MessageDialog::showWarning(this, QStringLiteral("提示"), QStringLiteral("当前没有可导出的数据"));
        return;
    }

    QString desktopPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
    DiskGuard::ensureFreePercent(desktopPath, { QStringLiteral("操作复核导出_*.csv") });

    QString fileName = QStringLiteral("操作复核导出_%1.csv")
        .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));
    QString filePath = QDir(desktopPath).filePath(fileName);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) {
        MessageDialog::showError(this, QStringLiteral("导出失败"),
            QStringLiteral("无法写入文件：\n%1").arg(filePath));
        return;
    }

    auto cell = [](const QString& text) {
        QString value = text;
        if (value.contains(",") || value.contains("\"")) {
            value.replace("\"", "\"\"");
            value = "\"" + value + "\"";
        }
        return value;
    };

    QString csv;
    QTextStream ts(&csv);
    ts << QStringLiteral("操作时间,操作人,操作类型,工具名称,告警结果,工具状态,事件详情,来源类型,来源标识,排序时间\n");
    for (int i = 0; i < rows.size(); ++i) {
        QJsonObject row = rows[i].toObject();
        ts << cell(row["event_time"].toString()) << ','
           << cell(row["user_name"].toString()) << ','
           << cell(row["operation_type"].toString()) << ','
           << cell(row["tool_name"].toString()) << ','
           << cell(row["alert_result"].toString()) << ','
           << cell(row["tool_status"].toString()) << ','
           << cell(row["event_detail"].toString()) << ','
           << cell(row["source_type"].toString()) << ','
           << cell(row["source_key"].toString()) << ','
           << cell(row["sort_time"].toString()) << '\n';
    }

    file.write("\xEF\xBB\xBF");
    file.write(csv.toUtf8());
    file.close();

    showExportSuccess(filePath, rows.size());
}

/**
 * @brief 显示导出成功提示
 * @param path CSV 文件完整路径
 * @param rowCount 导出的记录条数
 */
void LedgerStatsPage::showExportSuccess(const QString& path, int rowCount) {
    MessageDialog::showSuccess(this, QStringLiteral("导出成功"),
        QStringLiteral("已导出 %1 条数据\n\n文件位置：\n%2").arg(rowCount).arg(path));
}

/**
 * @brief 数字滚动动画：每次从1开始跳转到目标值
 * @param label 参数 label（类型与取值约束见函数签名）
 * @param targetValue 参数 targetValue（类型与取值约束见函数签名）
 */
void LedgerStatsPage::setStatValue(QLabel* label, int targetValue) {
    if (!label) return;

    QWidget* card = label->parentWidget();
    if (!card) {
        label->setText(QString::number(targetValue));
        return;
    }

    QVariantMap animData = card->property("animData").toMap();
    animData["targetValue"] = targetValue;
    animData["currentValue"] = 1;  // 始终从1开始滚动
    animData["steps"] = 0;
    animData["maxSteps"] = 20;
    card->setProperty("animData", animData);

    QTimer* animTimer = card->findChild<QTimer*>();
    if (!animTimer) {
        animTimer = new QTimer(card);
        animTimer->setInterval(30);
        QObject::connect(animTimer, &QTimer::timeout, card, [card, label, animTimer]() {
            QVariantMap data = card->property("animData").toMap();
            if (data.isEmpty()) { animTimer->stop(); return; }
            int current = data["currentValue"].toInt();
            int target = data["targetValue"].toInt();
            int steps = data["steps"].toInt();
            int maxSteps = data["maxSteps"].toInt();
            if (steps >= maxSteps) {
                label->setText(QString::number(target));
                card->setProperty("animData", QVariantMap());
                animTimer->stop();
                return;
            }
            int newValue = current + (target - current) * (steps + 1) / maxSteps;
            label->setText(QString::number(newValue));
            data["currentValue"] = newValue;
            data["steps"] = steps + 1;
            card->setProperty("animData", data);
        });
    }
    animTimer->start();
}
