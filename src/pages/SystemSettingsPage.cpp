/**
 * @file SystemSettingsPage.cpp
 * @brief 系统设置页面实现 - 1:1复刻BS端SystemSettings.vue
 * @author 袁燕
 *
 * 实现系统设置页各项设置功能，与后台功能保持一致
 * 布局：三个分页（告警参数/借还设置/备份管理）
 * 顶部工具栏：保存全部设置按钮
 */

#include "SystemSettingsPage.h"
#include "utils/StyleHelper.h"
#include "components/FormFactory.h"  // 表单控件工厂（收敛重复lambda）
#include "common/AppConfig.h"  // 配置读写
#include "common/Constants.h"  // 本页使用的配置常量
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include "components/MessageDialog.h"
#include <QDebug>
#include <QFrame>
#include <QSpinBox>
#include <QSlider>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>  // 页面切换还原
#include <QHideEvent>
#include <QTimer>        // 自动备份定时调度
#include <QDate>         // 自动备份按日期去重


/**
 * @brief 构造函数，初始化 SystemSettingsPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
SystemSettingsPage::SystemSettingsPage(QWidget* parent) : QWidget(parent) {
    setupUI();
}

/**
 * @brief 构建页面界面：读取 .ui 静态布局并补充动态控件
 */
void SystemSettingsPage::setupUI() {
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(24, 24, 24, 24);  // 24对齐其他页面
    mainLayout->setSpacing(16);  // 16对齐其他页面

    // 标题栏：与其他页面 20px标题一致 + 蓝色实底主操作按钮
    auto* titleBar = new QHBoxLayout();
    titleBar->setContentsMargins(0, 0, 0, 0);
    titleBar->setSpacing(12);
    auto* title = new QLabel(QStringLiteral("系统设置"));
    title->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + ";font-weight:700;color:#1a1a2e;background:transparent;");  // 20对齐
    titleBar->addWidget(title);
    titleBar->addStretch();

    // 操作按钮统一风格：主操作蓝色实底
    m_saveAllBtn = new QPushButton(QStringLiteral("保存全部设置"));
    m_saveAllBtn->setStyleSheet(
        "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:10px;"
        "padding:10px 22px;" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
        "QPushButton:hover{background:#3d8ae0;}"
        "QPushButton:pressed{background:#2e7bd6;}"
    );
    m_saveAllBtn->setCursor(Qt::PointingHandCursor);
    connect(m_saveAllBtn, &QPushButton::clicked, this, &SystemSettingsPage::onSaveAll);

    titleBar->addWidget(m_saveAllBtn);
    mainLayout->addLayout(titleBar);

    // 选项卡栏：与借用页QTabWidget风格一致（灰底白选中+主色下划线）
    auto* tabContainer = new QFrame();
    tabContainer->setAttribute(Qt::WA_StyledBackground, true);
    tabContainer->setStyleSheet(
        "QFrame{background:#fff;border-radius:12px;border:1px solid #f0f0f0;}"
    );
    auto* tabBar = new QHBoxLayout(tabContainer);
    tabBar->setSpacing(4);
    tabBar->setContentsMargins(5, 5, 5, 5);

    QStringList tabLabels = {QStringLiteral("告警参数"),
                            QStringLiteral("借还设置"), QStringLiteral("备份管理")};
    m_tabLabels.clear();
    for (int i = 0; i < tabLabels.size(); ++i) {
        auto* tab = new QLabel(tabLabels[i]);
        tab->setProperty("tabIndex", i);
        tab->setCursor(Qt::PointingHandCursor);
        tab->setAlignment(Qt::AlignCenter);
        tab->installEventFilter(this);
        m_tabLabels.append(tab);
        // 全部选项卡均加入标签栏：告警参数面板配置蜂鸣器/LED/逾期/柜门/断电/自动确认，
        // 是系统设置必需功能，必须保持可达
        tabBar->addWidget(tab);
    }
    tabBar->addStretch();
    mainLayout->addWidget(tabContainer);
    m_activeTabIndex = 0;
    updateTabStyles();

    // QStackedWidget切换，去掉滚动
    // 备份面板内容多，单独包QScrollArea避免字体压扁
    m_stackedWidget = new QStackedWidget();
    m_stackedWidget->addWidget(createAlertPanel());
    m_stackedWidget->addWidget(createBorrowPanel());
    // 备份面板内容多，用QScrollArea包裹
    auto* backupScroll = new QScrollArea();
    backupScroll->setWidgetResizable(true);
    backupScroll->setFrameShape(QFrame::NoFrame);
    backupScroll->setStyleSheet("QScrollArea{background:transparent;border:none;}"
                                "QScrollBar:vertical{width:8px;background:#f5f5f5;border-radius:4px;}"
                                "QScrollBar::handle:vertical{background:#ccc;border-radius:4px;min-height:40px;}"
                                "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0px;}");
    m_backupPanel = createBackupPanel();
    m_backupPanel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    backupScroll->setWidget(m_backupPanel);
    m_stackedWidget->addWidget(backupScroll);
    mainLayout->addWidget(m_stackedWidget, 1);

    // 默认显示第一个Tab
    m_activeTabIndex = 0;
    updateTabStyles();

    // 启动自动备份调度（每小时轮询，按设定的周期+上次备份日期判断是否需要备份）
    initBackupScheduler();
}

/**
 * @brief 按当前选中项刷新各选项卡的样式
 */
void SystemSettingsPage::updateTabStyles() {
    // Tab样式与借用页QTabWidget一致：灰底白选中+主色下划线，去渐变胶囊
    for (int i = 0; i < m_tabLabels.size(); ++i) {
        if (i == m_activeTabIndex) {
            m_tabLabels[i]->setStyleSheet(
                QString("" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;padding:10px 24px;border-radius:10px 10px 0 0;"
                        "color:%1;background:#fff;min-height:44px;"
                        "border-bottom:3px solid %1;")
                .arg(StyleHelper::primaryColor()));
        } else {
            m_tabLabels[i]->setStyleSheet(StyleHelper::panelTitleBar());
        }
    }
}

/**
 * @brief switchTab（QStackedWidget切换）
 * @param index 索引编号
 */
void SystemSettingsPage::switchTab(int index) {
    if (index < 0 || index >= m_tabLabels.size()) return;
    m_activeTabIndex = index;
    updateTabStyles();
    if (m_stackedWidget) {
        m_stackedWidget->setCurrentIndex(index);
    }
}

/**
 * @brief 事件过滤器：拦截控件与窗口事件并转交专用处理
 * @param watched 参数 watched（类型与取值约束见函数签名）
 * @param event 事件对象，由 Qt 事件系统传入
 * @return 操作是否成功（true=成功，false=失败）
 */
bool SystemSettingsPage::eventFilter(QObject* watched, QEvent* event) {
    // 简化：Tab点击切换QStackedWidget + Hover效果，去掉滚动和焦点高亮
    if (event->type() == QEvent::MouseButtonPress) {
        for (int i = 0; i < m_tabLabels.size(); ++i) {
            if (watched == m_tabLabels[i]) {
                switchTab(i);
                break;
            }
        }
    } else if (event->type() == QEvent::Enter) {
        for (int i = 0; i < m_tabLabels.size(); ++i) {
            if (watched == m_tabLabels[i] && i != m_activeTabIndex) {
                m_tabLabels[i]->setStyleSheet(
                    QString("" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;padding:10px 24px;border-radius:10px 10px 0 0;"
                            "color:%1;background:#e8f0fe;min-height:44px;")
                        .arg(StyleHelper::primaryColor())
                );
                break;
            }
        }
    } else if (event->type() == QEvent::Leave) {
        for (int i = 0; i < m_tabLabels.size(); ++i) {
            if (watched == m_tabLabels[i] && i != m_activeTabIndex) {
                m_tabLabels[i]->setStyleSheet(StyleHelper::panelTitleBar());
                break;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

/**
 * @brief 构建告警参数面板：逾期告警阈值与无操作自动退出时长。
 * @return 构建并返回的界面控件，由调用方负责布局到页面
 */
QWidget* SystemSettingsPage::createAlertPanel() {
    auto* panel = new QFrame();
    panel->setObjectName("alertPanel");
    panel->setStyleSheet(QString("QFrame#alertPanel{background:white;border-radius:12px;border:none;}"));
    auto* layout = new QVBoxLayout(panel);
    layout->setSpacing(6);
    layout->setContentsMargins(20, 10, 20, 10);

    auto* titleRow = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("告警参数配置"));
    title->setStyleSheet(StyleHelper::sectionTitle());
    titleRow->addWidget(title);
    titleRow->addStretch();
    layout->addLayout(titleRow);
    auto* sep = new QFrame(); sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(StyleHelper::separatorLine());
    layout->addWidget(sep);

    auto* form = new QFormLayout();
    form->setSpacing(8);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);  // 表单字段自动扩展
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);  // 标签右对齐
    // 统一开关样式 统一22px indicator + 选中态蓝色

    m_overdueSpin = new QSpinBox();
    m_overdueSpin->setRange(1, 168);
    m_overdueSpin->setValue(24);
    m_overdueSpin->setSuffix(QStringLiteral(" 小时"));
    m_overdueSpin->setStyleSheet(StyleHelper::settingSpinBox());
    form->addRow(FormFactory::formLabel(QStringLiteral("逾期告警阈值")), m_overdueSpin);

    m_idleLogoutSpin = new QSpinBox();
    m_idleLogoutSpin->setRange(SC::IDLE_LOGOUT_MIN_MINUTES, SC::IDLE_LOGOUT_MAX_MINUTES);
    m_idleLogoutSpin->setValue(SC::IDLE_LOGOUT_MINUTES);
    m_idleLogoutSpin->setSuffix(QStringLiteral(" 分钟"));
    m_idleLogoutSpin->setStyleSheet(StyleHelper::settingSpinBox());
    form->addRow(FormFactory::formLabel(QStringLiteral("无操作自动退出")), m_idleLogoutSpin);

    layout->addLayout(form);

    // 保存栏：右对齐+顶部分割线，48px按钮
    auto* saveBar = new QFrame();
    saveBar->setStyleSheet(StyleHelper::saveBarSeparator());
    auto* saveBarLayout = new QHBoxLayout(saveBar);
    saveBarLayout->setContentsMargins(0, 8, 0, 0);  // 8
    saveBarLayout->addStretch();
    auto* saveBtn = new QPushButton(QStringLiteral("保存告警设置"));
    saveBtn->setStyleSheet(StyleHelper::settingSaveBtn());
    saveBtn->setCursor(Qt::PointingHandCursor);
    connect(saveBtn, &QPushButton::clicked, this, &SystemSettingsPage::onSaveAlert);
    saveBarLayout->addWidget(saveBtn);
    layout->addWidget(saveBar);

    return panel;
}

/**
 * @brief SystemSettingsPage::refresh 的业务实现
 */
void SystemSettingsPage::refresh() {
}

/**
 * @brief 处理全部
 */
void SystemSettingsPage::onSaveAll() {
    // 保存全部配置到本地INI文件
    if (saveConfigToIni()) {
        MessageDialog::showSuccess(this, QStringLiteral("成功"), QStringLiteral("全部设置已保存到本地配置文件"));
    }
}

/**
 * @brief 处理告警
 */
void SystemSettingsPage::onSaveAlert() {
    // 保存告警配置到本地INI文件
    auto& cfg = AppConfig::instance();
    cfg.setAlertOverdueHours(m_overdueSpin->value());
    cfg.setIdleLogoutMinutes(m_idleLogoutSpin->value());
    cfg.save();

    snapshotSettings();
    MessageDialog::showSuccess(this, QStringLiteral("成功"), QStringLiteral("告警设置已保存到本地配置文件"));
}

/**
 * @brief 处理借用
 */
void SystemSettingsPage::onSaveBorrow() {
    // 保存借还配置到本地INI文件
    auto& cfg = AppConfig::instance();
    cfg.setBorrowDefaultPeriod(m_defaultPeriodSpin->value());
    cfg.setBorrowReturnBuffer(m_returnBufferSpin->value());
    cfg.setBorrowBrightness(m_brightnessSlider->value());
    cfg.save();

    snapshotSettings();
    applyDisplayBrightness(m_brightnessSlider->value());
    MessageDialog::showSuccess(this, QStringLiteral("成功"), QStringLiteral("借还设置已保存到本地配置文件"));
}

/**
 * @brief 处理备份
 */
void SystemSettingsPage::onSaveBackup() {
    // 保存备份配置到本地INI文件
    auto& cfg = AppConfig::instance();
    cfg.setBackupAutoEnabled(m_autoBackupCheck->isChecked());
    cfg.setBackupPeriod(m_backupPeriod);
    cfg.setBackupPath(m_backupPathEdit->text());
    cfg.save();

    snapshotSettings();
    // 保存备份设置后立即执行一次备份，并注册定时备份任务
    if (m_autoBackupCheck->isChecked()) {
        performDatabaseBackup();
    }
    MessageDialog::showSuccess(this, QStringLiteral("成功"), QStringLiteral("备份设置已保存到本地配置文件"));
}

/// 判断是否应在今天执行一次自动备份（已按"今天是否已备份"去重）
/// @param period     备份周期：0=每日, 1=每周一, 2=每周日
/// @param lastBackup 上次成功备份日期（空=从未备份）
/// @param today      今天日期
/// @return 今天是否应备份一次
static bool shouldRunAutoBackup(int period, const QDate& lastBackup, const QDate& today) {
    if (!today.isValid()) return false;
    // 今天已经备份过则跳过；空日期视为从未备份，不跳过
    if (!lastBackup.isNull() && today <= lastBackup) return false;
    switch (period) {
    case 1: return today.dayOfWeek() == Qt::Monday;    // 每周一
    case 2: return today.dayOfWeek() == Qt::Sunday;    // 每周日
    default: return true;                               // 每日
    }
}

/**
 * @brief 启动自动备份定时器：每小时轮询一次，并在启动后立即检查一次
 * @note 立即检查是为了覆盖"今天该备份、但程序在设定的备份时刻之后才打开"的情况
 */
void SystemSettingsPage::initBackupScheduler() {
    if (m_backupTimer) return;
    m_backupTimer = new QTimer(this);
    m_backupTimer->setInterval(60 * 60 * 1000);  // 每小时轮询一次
    connect(m_backupTimer, &QTimer::timeout, this, &SystemSettingsPage::onBackupTimerTick);
    m_backupTimer->start();
    // 启动后立即检查一次：捕捉"当天是备份日但程序在备份时间点之后才启动"的场景
    QTimer::singleShot(0, this, &SystemSettingsPage::onBackupTimerTick);
}

/**
 * @brief 定时器到点时判断要不要备份：备份开关开着、且今天到了备份周期才执行
 */
void SystemSettingsPage::onBackupTimerTick() {
    auto& cfg = AppConfig::instance();
    if (!cfg.backupAutoEnabled()) return;
    const QDate today = QDate::currentDate();
    if (!shouldRunAutoBackup(cfg.backupPeriod(), cfg.lastBackupDate(), today)) return;
    performDatabaseBackup();
}

/**
 * @brief 统一设置一组按钮的选中态样式
 * @param buttons 按钮数组（元素可为空指针，空指针自动跳过）
 * @param count 数组内按钮个数
 * @param selectedIndex 选中项下标；其余按钮显示为默认色
 * @return 无
 */
void SystemSettingsPage::applyButtonGroupStyle(QPushButton* const* buttons, int count, int selectedIndex) {
    for (int i = 0; i < count; ++i) {
        if (!buttons[i]) continue;
        const bool selected = (i == selectedIndex);
        buttons[i]->setChecked(selected);
        buttons[i]->setStyleSheet(selected ? StyleHelper::buttonGroupPrimary()
                                          : StyleHelper::buttonGroupDefault());
    }
}

/**
 * @brief 备份周期按钮组样式更新 — 44px高统一风格
 */
void SystemSettingsPage::updateBackupPeriodBtnStyles() {
    QPushButton* btns[3] = { m_backupBtn1, m_backupBtn2, m_backupBtn3 };
    applyButtonGroupStyle(btns, 3, m_backupPeriod);
}

/**
 * @brief 进入页面时从INI文件加载配置，然后备份快照
 * @param event 事件对象，由 Qt 事件系统传入
 */
void SystemSettingsPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    loadConfigFromIni();  // 从本地INI文件加载配置到UI
    snapshotSettings();      // 再备份快照
}

/**
 * @brief 页面隐藏时检测未保存设置并询问是否保存
 * @param event 事件对象，由 Qt 事件系统传入
 */
void SystemSettingsPage::hideEvent(QHideEvent* event) {
    // 只要存在未保存改动（与进入页面时的快照不一致）就提示，避免静默丢失用户设置。
    // 不依赖"是否点过保存按钮"：点过某分项保存后仍改了其它项，关闭时同样需要提示。
    if (isDirty()) {
        // 有未保存修改 → 弹窗询问（保存 / 不保存，无取消按钮）
        int choice = MessageDialog::showDirtyConfirm(
            this,
            QStringLiteral("保存配置"),
            QStringLiteral("系统设置有修改，是否保存到本地配置文件？")
        );
        if (choice == 1) {
            // 用户点击"保存"：写入全部当前 UI 值（含尚未单独保存的其它面板）
            saveConfigToIni();
        }
        // choice == 0 → "不保存"，直接离开
    }
    QWidget::hideEvent(event);
}

/**
 * @brief 检测UI当前值是否与快照不同
 * @return 操作是否成功（true=成功，false=失败）
 */
bool SystemSettingsPage::isDirty() {
    if (!m_overdueSpin || m_overdueSpin->value() != m_snapshot.overdueHours) return true;
    if (!m_idleLogoutSpin || m_idleLogoutSpin->value() != m_snapshot.idleLogoutMinutes) return true;

    // 借还设置仅检测下方三个控件："单次最大借出数量"没有对应输入控件，不存在用户修改入口，不参与脏数据检测
    if (!m_defaultPeriodSpin || m_defaultPeriodSpin->value() != m_snapshot.defaultPeriod) return true;
    if (!m_returnBufferSpin || m_returnBufferSpin->value() != m_snapshot.returnBuffer) return true;
    if (!m_brightnessSlider || m_brightnessSlider->value() != m_snapshot.brightness) return true;

    if (!m_autoBackupCheck || m_autoBackupCheck->isChecked() != m_snapshot.autoBackup) return true;
    if (m_backupPeriod != m_snapshot.backupPeriod) return true;
    if (!m_backupPathEdit || m_backupPathEdit->text() != m_snapshot.backupPath) return true;

    return false;  // 无修改
}

/**
 * @brief 从本地INI文件加载配置到UI控件
 */
void SystemSettingsPage::loadConfigFromIni() {
    auto& cfg = AppConfig::instance();

    // 告警参数
    m_overdueSpin->setValue(cfg.alertOverdueHours());
    m_idleLogoutSpin->setValue(cfg.idleLogoutMinutes());

    // 借还设置
    m_defaultPeriodSpin->setValue(cfg.borrowDefaultPeriod());
    m_returnBufferSpin->setValue(cfg.borrowReturnBuffer());
    m_brightnessSlider->setValue(cfg.borrowBrightness());

    // 备份管理
    m_autoBackupCheck->setChecked(cfg.backupAutoEnabled());
    m_backupPeriod = cfg.backupPeriod(); updateBackupPeriodBtnStyles();
    m_backupPathEdit->setText(cfg.backupPath());
}

/**
 * @brief 将当前UI值全部写入本地INI文件
 * @return 操作是否成功（true=成功，false=失败）
 */
bool SystemSettingsPage::saveConfigToIni() {
    auto& cfg = AppConfig::instance();

    // 告警参数
    cfg.setAlertOverdueHours(m_overdueSpin->value());
    cfg.setIdleLogoutMinutes(m_idleLogoutSpin->value());

    // 借还设置
    cfg.setBorrowDefaultPeriod(m_defaultPeriodSpin->value());
    cfg.setBorrowReturnBuffer(m_returnBufferSpin->value());
    cfg.setBorrowBrightness(m_brightnessSlider->value());

    // 备份管理
    cfg.setBackupAutoEnabled(m_autoBackupCheck->isChecked());
    cfg.setBackupPeriod(m_backupPeriod);
    cfg.setBackupPath(m_backupPathEdit->text());

    cfg.save();
    snapshotSettings();
    return true;
}

/**
 * @brief 备份当前所有UI控件的值到快照
 */
void SystemSettingsPage::snapshotSettings() {
    // 告警参数
    m_snapshot.overdueHours = m_overdueSpin ? m_overdueSpin->value() : SC::ALERT_OVERDUE_HOURS;
    m_snapshot.idleLogoutMinutes = m_idleLogoutSpin ? m_idleLogoutSpin->value() : SC::IDLE_LOGOUT_MINUTES;

    // 借还设置
    m_snapshot.defaultPeriod = m_defaultPeriodSpin ? m_defaultPeriodSpin->value() : 48;
    m_snapshot.returnBuffer = m_returnBufferSpin ? m_returnBufferSpin->value() : 30;
    m_snapshot.brightness = m_brightnessSlider ? m_brightnessSlider->value() : 80;

    // 备份管理
    m_snapshot.autoBackup = m_autoBackupCheck ? m_autoBackupCheck->isChecked() : true;
    m_snapshot.backupPeriod = m_backupPeriod;
    m_snapshot.backupPath = m_backupPathEdit ? m_backupPathEdit->text() : SC::defaultBackupPath();
}
