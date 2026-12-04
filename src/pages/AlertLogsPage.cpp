/**
 * @file AlertLogsPage.cpp
 * @brief 告警日志页面实现 - 系统告警与操作告警共用：静态布局在AlertLogsPage.ui，本文件只含动态构建与业务逻辑
 * @author 袁燕
 */
#include "AlertLogsPage.h"
#include "ui_AlertLogsPage.h"
#include <QTableWidget>  // 告警日志表格
#include <QDateTime>  // 告警时间简化格式化
#include <QHeaderView>
#include <QDebug>
#include "common/Constants.h"
#include "common/PositionFormatter.h"  // 告警内容去柜号前缀
#include "services/SettingService.h"  // 分页列表数据源
#include "services/AlertService.h"    // 告警类型列表
#include "components/FilterHeaderView.h"
#include "components/TableHeaderFilter.h"
#include "components/PaginationBar.h"

/**
 * @brief 构造告警日志页面：读取 .ui 静态布局并构建表头筛选与信号槽
 * @param parent 父窗口
 * @return 无
 */
AlertLogsPage::AlertLogsPage(QWidget* parent) : QWidget(parent), ui(new Ui::AlertLogsPage) {
    ui->setupUi(this);  // 静态布局来自AlertLogsPage.ui（Qt Designer可视化维护）
    setupUI();          // 动态部分：表头筛选、信号槽连接
}

/**
 * @brief 析构告警日志页面，释放静态布局
 * @param 无
 * @return 无
 */
AlertLogsPage::~AlertLogsPage() {
    delete ui;
}

/**
 * @brief 构建页面界面：读取 .ui 静态布局并补充动态控件
 * @param 无
 * @return 无
 */
void AlertLogsPage::setupUI() {
    m_table = ui->table;
    m_paginationBar = ui->paginationBar;

    // 用自绘筛选三角的自定义表头替换默认表头，后续列宽/高度设置作用于新表头
    m_filterHeader = new FilterHeaderView(m_table);
    m_table->setHorizontalHeader(m_filterHeader);

    // 表格只显示 告警时间/告警类型/告警内容 三列
    m_table->setColumnCount(3);
    m_table->setHorizontalHeaderLabels({QStringLiteral("告警时间"),
                                        QStringLiteral("告警类型"),
                                        QStringLiteral("告警内容")});
    // 列宽策略：时间按内容自适应(麒麟字体渲染较宽,固定190会截断),
    // 类型按内容自适应，告警内容列拉伸占满剩余宽度
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->horizontalHeader()->setStretchLastSection(false);
    m_table->horizontalHeader()->setMinimumSectionSize(60);
    m_table->horizontalHeader()->setFixedHeight(48);  // 表头固定48px，为自绘筛选箭头预留空间

    // 分页按钮
    connect(m_paginationBar, &PaginationBar::prevClicked, this, &AlertLogsPage::onPrevPage);
    connect(m_paginationBar, &PaginationBar::nextClicked, this, &AlertLogsPage::onNextPage);

    // 统计卡片区域不参与本页三列显示，整行隐藏
    ui->cardsContainer->setVisible(false);

    // 表头筛选：告警类型
    setupHeaderFilters();
}

/**
 * @brief 注册告警类型筛选控制器到自绘表头第1列，控制器隐藏后仅作为弹窗入口
 * @param 无
 * @return 无
 */
void AlertLogsPage::setupHeaderFilters() {
    m_typeHeaderFilter = new TableHeaderFilter(QStringLiteral("告警类型"), m_table);
    m_typeHeaderFilter->setObjectName(QStringLiteral("typeHeaderFilter"));
    connect(m_typeHeaderFilter, &TableHeaderFilter::selectionChanged,
            this, &AlertLogsPage::onTypeFilterChanged);
    m_filterHeader->setFilterColumn(1, m_typeHeaderFilter);
    m_typeHeaderFilter->hide();
}

/**
 * @brief 按当前类别刷新告警类型筛选选项，切换类别时清空旧选择
 * @param 无
 * @return 无
 */
void AlertLogsPage::refreshTypeFilterOptions() {
    const QStringList codes = categoryTypeCodes();
    QStringList names;
    for (const QString& code : codes) {
        const QString name = m_typeMap.value(code);
        if (!name.isEmpty() && !names.contains(name)) names.append(name);
    }
    names.sort();
    // 清空旧选择，防止上一类别中文名残留导致列表空
    m_typeHeaderFilter->setSelected({});
    m_typeHeaderFilter->setOptions(names);
    m_categoryOptionsDirty = false;
}

/**
 * @brief 注入当前页面显示的告警类别
 * @param category 类别：System=系统告警，Operation=操作告警
 * @return 无
 * @note 类别切换后类型筛选选项随之更新；列表在下次 refresh() 时按新类别查询
 */
void AlertLogsPage::setCategory(Category category) {
    if (m_category == category && !m_categoryOptionsDirty) return;
    m_category = category;
    m_categoryOptionsDirty = true;
    // 类型缓存已就绪时立即刷新筛选选项，否则等 refresh() 消费 dirty
    if (!m_typeMap.isEmpty()) refreshTypeFilterOptions();
}

/**
 * @brief 当前类别包含的告警类型编码集合
 * @return 类别对应的 type_code 列表（单一来源为 SC::ALERT_*_TYPES 常量）
 */
QStringList AlertLogsPage::categoryTypeCodes() const {
    return (m_category == Category::System)
           ? SC::ALERT_SYSTEM_TYPES
           : SC::ALERT_OPERATION_TYPES;
}

/**
 * @brief 刷新页面数据与筛选选项
 * @param 无
 * @return 无
 */
void AlertLogsPage::refresh() {
    // 首次进入时从数据库加载告警类型列表
    if (m_typeMap.isEmpty()) loadAlertTypes();
    // 类别切换后重建类型筛选选项（只显示本类别类型）
    if (m_categoryOptionsDirty) refreshTypeFilterOptions();
    loadAlerts();
}

/**
 * @brief 告警类型表头筛选变化：从第1页重新加载
 * @param selected 勾选的告警类型中文名集合，空=不过滤
 * @return 无
 */
void AlertLogsPage::onTypeFilterChanged(const QStringList& selected) {
    Q_UNUSED(selected);
    m_currentPage = 1;
    loadAlerts();
}

/**
 * @brief 构建类型筛选条件：类别约束与表头勾选合并
 * @param 无
 * @return 逗号分隔的 type_code 串（传给 DAO 的 IN 查询）
 */
QString AlertLogsPage::buildDbTypeFilter() const {
    const QStringList allCodes = categoryTypeCodes();
    const QStringList selectedNames = m_typeHeaderFilter->selected();
    // 未勾选时保留类别约束，防止跨类别告警混入
    if (selectedNames.isEmpty()) return allCodes.join(",");

    QStringList dbTypes;
    for (const QString& name : selectedNames) {
        const QString code = m_typeMap.key(name);
        if (!code.isEmpty() && allCodes.contains(code) && !dbTypes.contains(code)) {
            dbTypes.append(code);
        }
    }
    // 映射后无有效编码时兜底本类别全部类型
    return dbTypes.isEmpty() ? allCodes.join(",") : dbTypes.join(",");
}

/**
 * @brief 加载告警列表（三列：告警时间/告警类型/告警内容）
 * @param 无
 * @return 无
 */
void AlertLogsPage::loadAlerts() {
    // 从数据库sys_alert表JOIN加载真实告警数据；类型条件已含类别约束
    QString dbType = buildDbTypeFilter();

    SettingService svc;
    // 服务端分页，使用m_currentPage/m_pageSize；告警内容关键词不做过滤
    QJsonObject pageResult = svc.getAllAlerts(m_currentPage, m_pageSize, dbType, QString(), QString());
    QJsonArray list = pageResult["list"].toArray();
    m_totalRecords = pageResult["total"].toInt();

    qInfo() << "[AlertLogsPage] loadAlerts: total=" << m_totalRecords << ", listSize=" << list.size()
            << ", dbType=" << dbType;

    // 更新分页信息
    int totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    m_paginationBar->setPageInfo(m_currentPage, totalPages);
    m_paginationBar->setTotalRecords(m_totalRecords);

    // 填充表格（3列：告警时间/告警类型/告警内容）
    m_table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        QJsonObject alert = list[i].toObject();

        // 列0：告警时间，简化显示：ISO原串"2026-10-16T17:04:58" → "2026-10-16 17:04"
        // 去掉T与秒，与出入库记录/操作日志风格统一；解析失败回退原串
        QDateTime dt = QDateTime::fromString(alert["createdAt"].toString(), Qt::ISODate);
        if (!dt.isValid()) dt = QDateTime::fromString(alert["createdAt"].toString(), Qt::ISODateWithMs);
        QString time = dt.isValid() ? dt.toString(SC::DATE_TIME_FORMAT)
                                    : alert["createdAt"].toString();
        m_table->setItem(i, 0, new QTableWidgetItem(time));

        // 列1：告警类型 数据库已返回中文类型名，直接显示
        QString type = alert["alertType"].toString();
        m_table->setItem(i, 1, new QTableWidgetItem(type.isEmpty() ? "--" : type));

        // 列2：告警内容，历史文本中的货位可能带柜号前缀，显示时统一去掉
        m_table->setItem(i, 2, new QTableWidgetItem(common::stripCabinetPrefix(alert["content"].toString())));

        m_table->setRowHeight(i, 52);
    }
}

/**
 * @brief 从数据库加载启用的告警类型，建立 类型编码到类型名 缓存
 * @param 无
 * @return 无
 * @note 筛选选项的类别过滤与选项重建由 refreshTypeFilterOptions() 负责，此处只建缓存
 */
void AlertLogsPage::loadAlertTypes() {
    AlertService svc;
    QJsonArray types = svc.getAlertTypes();
    qInfo() << "[AlertLogsPage] loadAlertTypes: got" << types.size() << "types from DB";
    if (types.isEmpty()) {
        qWarning() << "[AlertLogsPage] 告警类型列表为空，数据库可能未初始化，尝试强制刷新";
        return;
    }
    m_typeMap.clear();
    for (int i = 0; i < types.size(); ++i) {
        QJsonObject t = types[i].toObject();
        m_typeMap[t["typeCode"].toString()] = t["typeName"].toString();
    }
}

/**
 * @brief 上一页
 * @param 无
 * @return 无
 */
void AlertLogsPage::onPrevPage() {
    if (m_currentPage > 1) {
        m_currentPage--;
        loadAlerts();
    }
}

/**
 * @brief 下一页
 * @param 无
 * @return 无
 */
void AlertLogsPage::onNextPage() {
    int totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    if (m_currentPage < totalPages) {
        m_currentPage++;
        loadAlerts();
    }
}
