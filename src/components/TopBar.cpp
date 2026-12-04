/**
 * @file TopBar.cpp
 * @brief 顶部栏实现：品牌标识、系统标题、版本号、工具统计与清点/详情入口、时钟、用户信息与电量状态
 * @author 袁燕
 */
#include "TopBar.h"
#include "common/AppConfig.h"  // 从AppConfig读取软件版本号
#include "utils/StyleHelper.h"  // 字号/颜色统一走 StyleHelper::Token
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QFont>
#include <QFontMetrics>
#include <QFrame>
#include <QDateTime>
#include <QPixmap>
#include <QFile>  // 麒麟电池状态读取

#ifdef Q_OS_WIN
#include <windows.h>  // GetSystemPowerStatus 电池状态
#endif

/**
 * @brief 构造函数，初始化 TopBar 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
TopBar::TopBar(QWidget* parent) : QWidget(parent) {
    setupUI();
    m_clockTimer = new QTimer(this);
    connect(m_clockTimer, &QTimer::timeout, this, &TopBar::updateClock);
    m_clockTimer->start(1000);
    updateClock();

    // 电池状态定时器，每15秒刷新一次
    // 电池状态变化较慢，15秒足够；避免频繁API调用影响性能
    m_statusTimer = new QTimer(this);
    connect(m_statusTimer, &QTimer::timeout, this, [this]() {
        updateBatteryStatus();
    });
    m_statusTimer->start(15000);
    updateBatteryStatus();
}

/**
 * @brief 构建顶部栏：品牌标识、系统标题、时钟、用户信息与退出按钮
 */
void TopBar::setupUI() {
    setFixedHeight(72);  // 72 增加触屏友好高度
    setStyleSheet(
        "TopBar { background:#ffffff; border-bottom:2px solid #e8ecf1; }");

    QHBoxLayout* layout = new QHBoxLayout(this);
    layout->setContentsMargins(16, 0, 16, 0);  // 16 收窄边距，防1024宽下右侧文字被挤断
    layout->setSpacing(0);
    layout->setAlignment(Qt::AlignVCenter);

    // ── 左侧：品牌区 ──
    QHBoxLayout* leftLayout = new QHBoxLayout();
    leftLayout->setSpacing(10);

    // 成飞电子公司Logo图标
    QLabel* logoIcon = new QLabel();
    logoIcon->setFixedSize(48, 48);
    logoIcon->setAlignment(Qt::AlignCenter);
    logoIcon->setStyleSheet("background:transparent;");
    QPixmap logoPix(":/resources/logo.png");
    if (!logoPix.isNull()) {
        logoIcon->setPixmap(logoPix.scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else {
        logoIcon->setText(QStringLiteral("CF"));
        logoIcon->setStyleSheet(StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " font-weight:bold; color:#1a1a2e; background:transparent;");
    }
    leftLayout->addWidget(logoIcon);

    // 分隔线
    QFrame* divider = new QFrame();
    divider->setFrameShape(QFrame::VLine);
    divider->setFixedSize(2, 32);
    divider->setStyleSheet("background:#e0e4e8; border:none;");
    leftLayout->addWidget(divider);

    // 品牌标题
    QLabel* brandTitle = new QLabel(QStringLiteral("智能工具柜管理系统"));
    brandTitle->setStyleSheet(
        "color:#1a1a2e; " + StyleHelper::fontSize(StyleHelper::Token::FontInput) + " font-weight:bold; "
        "letter-spacing:0px; background:transparent;");
    leftLayout->addWidget(brandTitle);

    // 软件版本号：紧邻系统标题右侧，竖线分隔
    m_versionLabel = new QLabel();
    m_versionLabel->setStyleSheet(
        "color:#b0b8c1; font-size:11px; font-weight:400; background:transparent; "
        "margin-left:6px; padding-left:10px; border-left:1px solid #e0e4e8;");
    leftLayout->addWidget(m_versionLabel);

    // 工具统计 + 清点/详情入口：紧跟版本号右侧，窄屏下统计文本省略避免挤断右侧用户信息
    // 用容器包装，登录页随用户信息区一并隐藏（统计属登录后的业务数据）
    m_statsArea = new QWidget();
    m_statsArea->setStyleSheet("background:transparent;");
    QHBoxLayout* statsLayout = new QHBoxLayout(m_statsArea);
    statsLayout->setSpacing(8);
    statsLayout->setContentsMargins(6, 0, 0, 0);

    m_statsLabel = new QLabel(QStringLiteral("共 -- 个工具 · 已借出 -- · 在库 --"));
    m_statsLabel->setAlignment(Qt::AlignVCenter | Qt::AlignLeft);
    m_statsLabel->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Preferred);
    m_statsLabel->setMaximumWidth(230);  // 限宽，1024宽下让位给右侧用户信息区
    m_statsLabel->setStyleSheet(
        "color:#8a8a8a; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + "background:transparent; font-weight:400;");
    statsLayout->addWidget(m_statsLabel);

    QFrame* statsDivider = new QFrame();
    statsDivider->setFrameShape(QFrame::VLine);
    statsDivider->setFixedSize(2, 20);
    statsDivider->setStyleSheet("background:#e0e4e8; border:none;");
    statsLayout->addWidget(statsDivider);

    // 清点/详情按钮：与"维护"按钮同款灰色胶囊样式，padding 更紧凑
    const QString capsuleBtnStyle =
        "QPushButton { "
        "  color:#666666; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + " font-weight:500; "
        "  border:none; border-radius:18px; min-height:36px; "
        "  background:transparent; padding:0 8px; "
        "}"
        "QPushButton:hover { "
        "  background:#f0f0f0; color:#333333; "
        "}"
        "QPushButton:pressed { "
        "  background:#e8e8e8; "
        "}";
    m_clearBtn = new QPushButton(QStringLiteral("清点"));
    m_clearBtn->setCursor(Qt::PointingHandCursor);
    m_clearBtn->setFixedHeight(36);
    m_clearBtn->setStyleSheet(capsuleBtnStyle);
    connect(m_clearBtn, &QPushButton::clicked, this, &TopBar::clearRequested);
    statsLayout->addWidget(m_clearBtn);

    m_detailBtn = new QPushButton(QStringLiteral("详情"));
    m_detailBtn->setCursor(Qt::PointingHandCursor);
    m_detailBtn->setFixedHeight(36);
    m_detailBtn->setStyleSheet(capsuleBtnStyle);
    connect(m_detailBtn, &QPushButton::clicked, this, &TopBar::detailRequested);
    statsLayout->addWidget(m_detailBtn);

    leftLayout->addWidget(m_statsArea);

    // "主页"按钮：子页面快速返回功能导航主页（登录页与导航页隐藏，由 MainWindow 控制）
    m_homeBtn = new QPushButton(QStringLiteral("🏠 主页"));
    m_homeBtn->setCursor(Qt::PointingHandCursor);
    m_homeBtn->setFixedHeight(36);
    m_homeBtn->setVisible(false);
    m_homeBtn->setStyleSheet(
        "QPushButton { "
        "  color:#666666; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + " font-weight:500; "
        "  border:none; border-radius:18px; min-height:36px; "
        "  background:transparent; padding:0 10px; "
        "}"
        "QPushButton:hover { "
        "  background:#f0f0f0; color:#333333; "
        "}"
        "QPushButton:pressed { "
        "  background:#e8e8e8; "
        "}");
    connect(m_homeBtn, &QPushButton::clicked, this, &TopBar::homeClicked);
    leftLayout->addWidget(m_homeBtn);

    layout->addLayout(leftLayout);
    layout->addStretch();

    // ── 右侧：时钟 + 用户信息 + 退出 ──
    // 用容器包装，登录页隐藏；按钮为无边框文字样式，hover时显示浅色胶囊背景
    m_rightArea = new QWidget();
    m_rightArea->setStyleSheet("background:transparent;");
    QHBoxLayout* rightLayout = new QHBoxLayout(m_rightArea);
    rightLayout->setContentsMargins(0, 0, 0, 0);
    rightLayout->setSpacing(10);  // 10 收窄间距，防1024宽下时钟/角色/品牌被挤断

    // 电池电量+网络状态指示器 — 小米极简美学
    // 设计理念：小图标+文字，淡色不抢眼，状态变化时颜色提醒
    // 放在时钟左侧，与用户信息区自然分隔

    // 电池电量指示器
    m_batteryLabel = new QLabel();
    m_batteryLabel->setStyleSheet(
        "color:#8a8a8a; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + "background:transparent; font-weight:400;"
        "padding:4px 10px; border-radius:14px;");
    m_batteryLabel->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(m_batteryLabel);

    // 实时时钟 — 淡灰色小字，弱化不抢眼，不带任何装饰背景
    m_clockLabel = new QLabel();
    m_clockLabel->setStyleSheet(
        "color:#8a8a8a; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + "background:transparent; font-weight:400;");
    m_clockLabel->setAlignment(Qt::AlignCenter);
    rightLayout->addWidget(m_clockLabel);

    // 用户信息区：仅显示姓名，自然衔接无需分隔点
    m_userNameLabel = new QLabel(QStringLiteral("未登录"));
    m_userNameLabel->setStyleSheet(
        "color:#1a1a2e; " + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + " font-weight:600; background:transparent;");
    rightLayout->addWidget(m_userNameLabel);

    // 小米极简按钮：无边框纯文字，hover时浅色背景胶囊形
    // 维护按钮：与注销同款灰色样式，点击全屏打开维护弹窗
    QPushButton* helpBtn = new QPushButton(QStringLiteral("维护"));
    helpBtn->setCursor(Qt::PointingHandCursor);
    helpBtn->setFixedHeight(36);
    helpBtn->setStyleSheet(
        "QPushButton { "
        "  color:#666666; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + " font-weight:500; "
        "  border:none; border-radius:18px; min-height:36px; "
        "  background:transparent; padding:0 10px; "
        "}"
        "QPushButton:hover { "
        "  background:#f0f0f0; color:#333333; "
        "}"
        "QPushButton:pressed { "
        "  background:#e8e8e8; "
        "}");
    connect(helpBtn, &QPushButton::clicked, this, &TopBar::helpClicked);
    rightLayout->addWidget(helpBtn);

    // 注销按钮：灰色文字，hover浅灰背景
    QPushButton* logoutBtn = new QPushButton(QStringLiteral("注销"));
    logoutBtn->setCursor(Qt::PointingHandCursor);
    logoutBtn->setFixedHeight(36);
    logoutBtn->setStyleSheet(
        "QPushButton { "
        "  color:#666666; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + " font-weight:500; "
        "  border:none; border-radius:18px; min-height:36px; "
        "  background:transparent; padding:0 10px; "
        "}"
        "QPushButton:hover { "
        "  background:#f0f0f0; color:#333333; "
        "}"
        "QPushButton:pressed { "
        "  background:#e8e8e8; "
        "}");
    connect(logoutBtn, &QPushButton::clicked, this, &TopBar::logoutClicked);
    rightLayout->addWidget(logoutBtn);

    layout->addWidget(m_rightArea);
}

/**
 * @brief 设置顶栏显示的用户姓名
 * @param name 用户姓名，为空时显示"未登录"
 */
void TopBar::setUserName(const QString& name) {
    m_userNameLabel->setText(name.isEmpty() ? QStringLiteral("未登录") : name);
}

/**
 * @brief 刷新顶栏时钟与日期显示
 */
void TopBar::updateClock() {
    // 显示格式：10-16 22:33（不显示年份与秒，适配1024宽顶栏）
    m_clockLabel->setText(
        QDateTime::currentDateTime().toString("MM-dd HH:mm"));
}

/// 更新电池电量显示（跨平台：Windows API + 麒麟sysfs）
/// Windows: GetSystemPowerStatus
/// 麒麟/Linux: 读取 /sys/class/power_supply/BAT0/capacity 和 status
/// 电量<20%红色警告，20~49%橙色，>=50%灰色正常；充电中>=80%绿色、其余蓝色
void TopBar::updateBatteryStatus() {
    if (!m_batteryLabel) return;

    int percent = -1;     // -1表示未知
    bool charging = false;

#ifdef Q_OS_WIN
    SYSTEM_POWER_STATUS sps;
    if (GetSystemPowerStatus(&sps)) {
        percent = sps.BatteryLifePercent;
        if (percent > 100) percent = -1;
        charging = (sps.ACLineStatus == 1);
    }
#else
    // 麒麟/Linux：读取sysfs电池信息
    QFile capFile("/sys/class/power_supply/BAT0/capacity");
    if (capFile.open(QIODevice::ReadOnly)) {
        percent = capFile.readAll().trimmed().toInt();
        capFile.close();
    }
    QFile statusFile("/sys/class/power_supply/BAT0/status");
    if (statusFile.open(QIODevice::ReadOnly)) {
        QString status = statusFile.readAll().trimmed();
        charging = (status == "Charging" || status == "Full");
        statusFile.close();
    }
#endif

    // 格式化显示
    QString percentStr = (percent >= 0 && percent <= 100) ? QString::number(percent) + "%" : QStringLiteral("--");
    QString icon;
    QString color;

    if (charging) {
        icon = QStringLiteral("⚡");
        color = (percent >= 80) ? "#43a047" : "#4da3ff";  // 充电中：高电量绿/低电量蓝
    } else if (percent < 0) {
        icon = QStringLiteral("🔋");
        color = "#8a8a8a";
    } else if (percent < 20) {
        icon = QStringLiteral("🔋");
        color = "#e74c3c";  // 低电量红色警告
    } else if (percent < 50) {
        icon = QStringLiteral("🔋");
        color = "#fa8c16";  // 中等电量橙色提醒
    } else {
        icon = QStringLiteral("🔋");
        color = "#8a8a8a";  // 正常灰色
    }

    m_batteryLabel->setText(QStringLiteral("%1 %2").arg(icon, percentStr));
    m_batteryLabel->setStyleSheet(QString(
        "color:%1; " + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + "background:transparent; font-weight:500;"
        "padding:4px 10px; border-radius:14px;").arg(color));
}

/**
 * @brief 控制登录后才显示的信息区（右侧用户信息与左侧工具统计）显隐
 * @param visible 是否可见，true 显示 false 隐藏
 */
void TopBar::setUserAreaVisible(bool visible) {
    if (m_rightArea) m_rightArea->setVisible(visible);
    setStatsVisible(visible);
}

/**
 * @brief 控制工具统计与清点/详情入口显隐（登录页隐藏）
 * @param visible 是否可见，true 显示 false 隐藏
 */
void TopBar::setStatsVisible(bool visible) {
    if (m_statsArea) m_statsArea->setVisible(visible);
}

/**
 * @brief 控制"主页"按钮显隐（登录页与功能导航主页隐藏，子页面显示）
 * @param visible 是否可见，true 显示 false 隐藏
 */
void TopBar::setHomeButtonVisible(bool visible) {
    if (m_homeBtn) m_homeBtn->setVisible(visible);
}

/**
 * @brief 外部注入版本号显示（页面层负责读配置，组件层只负责显示）
 * @param version 版本文本
 */
void TopBar::setVersionText(const QString& version) {
    if (!m_versionLabel) return;
    m_versionLabel->setText(version);
}

/**
 * @brief 外部注入工具统计文本，超宽时以省略号收尾避免挤断顶栏
 * @param text 统计文本（总数/已借出/在库，总数不含 checked_out）
 */
void TopBar::setStatsText(const QString& text) {
    if (!m_statsLabel) return;
    QFontMetrics metrics(m_statsLabel->font());
    m_statsLabel->setText(metrics.elidedText(text, Qt::ElideRight, m_statsLabel->maximumWidth()));
}
