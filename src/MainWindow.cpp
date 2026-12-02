/**
 * @file MainWindow.cpp
 * @brief 主窗口实现 - TopBar(68px) + 左侧264px深蓝侧边栏 + 页面栈
 * @author 袁燕
 */
#include "MainWindow.h"
#include "components/TopBar.h"
#include "pages/LoginPage.h"
#include "pages/MenuHomePage.h"  // 功能导航主页（登录后大按钮入口页）
#include "pages/UserManagementPage.h"
#include "pages/ToolManagementPage.h"
#include "pages/ToolBorrowPage.h"
#include "pages/ToolReturnPage.h"
#include "pages/ToolCheckinPage.h"
#include "pages/LedgerStatsPage.h"
#include "pages/AlertLogsPage.h"
#include "pages/HelpManualDialog.h"  // 顶栏"帮助"按钮的全屏操作手册
#include "pages/SystemSettingsPage.h"
#include "pages/CabinetSessionDialog.h"  // 普通用户智能柜会话（开柜提示+关柜清单）
#include "pages/ForceChangePasswordDialog.h"  // 首次登录强制修改初始密码
#include "comm/EdgeService.h"  // 与边缘计算机通信接口（识别结果适配后转给出入库页）
#include "services/AlertService.h"  // 摄像头状态变化落告警（通信事件→告警域）
#include "utils/StyleHelper.h"
#include "utils/ScreenFit.h"   // 全屏对话框按屏幕矩形铺满（麒麟窗口管理器兼容）
#include "common/AppConfig.h"  // 读取备份配置
#include "common/Constants.h"   // SC 命名空间常量
#include "common/StatusDisplay.h" // 操作类型/借用记录状态 中文文案与配色
#include "common/DatabaseManager.h"  // 备份检查
#include "common/DiskSpaceGuard.h"  // 备份前磁盘容量保护
#include "db/RecordDAO.h"  // 普通用户查询借用明细与操作日志（读直调DAO）
#include "db/ToolDAO.h"    // 一键清理盘点：全货位基线（读直调DAO）
#include "common/PositionFormatter.h"  // 一键清理：货位格式化与识别清单比对
#include "common/StatusValues.h"       // 用途取值（borrow/quality/damage）
#include "components/MessageDialog.h"  // 一键清理前置闸门失败提示
#include <memory>                      // 一键清理异步状态（共享指针防信号晚到悬垂）
#include <QScrollArea>
#include <QFont>
#include <QFrame>
#include <QLabel>
#include <QColor>
#include <QJsonArray>
#include <QTableWidget>
#include <QHeaderView>
#include <QDateTime>  // 操作日志时间简化格式化
#include <QApplication>  // qApp->quit()退出整个系统
#include <QGraphicsOpacityEffect>  // 页面切换淡入淡出动画
#include <QPropertyAnimation>
#include <QTimer>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFile>
#include <QDir>
#include <QProcess>

// ── 页面注册表（唯一真相源：页面名/栈索引/标题） ──
// 新人新增页面只需：1)本表加一行 2)setupUI()里addWidget 3)refreshPage()加一分支。
// 顺序必须与 setupUI() 中 m_stack->addWidget 的添加顺序一致（索引即栈位置）。
namespace {
struct PageDef { QString name; int index; QString title; };
static const QVector<PageDef>& pageRegistry() {
    static const QVector<PageDef> reg = {
        {"login",       0,  QString()},
        {"users",       1,  QStringLiteral("人员管理")},
        {"tools",       2,  QStringLiteral("工具管理")},
        {"borrow",      3,  QStringLiteral("工具借用")},
        {"return",      4,  QStringLiteral("工具归还")},
        {"checkin",     5,  QStringLiteral("工具出入库")},
        {"ledger",      6,  QStringLiteral("导入导出")},
        {"alerts_sys",  7,  QStringLiteral("系统告警")},   // 与操作告警共用 AlertLogsPage，索引相同
        {"alerts_op",   7,  QStringLiteral("操作告警")},
        {"settings",    8,  QStringLiteral("系统设置")},
        {"home",        9,  QStringLiteral("功能主页")},
    };
    return reg;
}

// 普通用户与管理员共用的导航卡片动作标识（非页面名，onMenuCardClicked 内分流处理）
const QString kActionBorrowReturn = QStringLiteral("borrow_return");  // 借用/归还会话
const QString kActionQuery        = QStringLiteral("query");          // 借用明细查询
const QString kActionOpLog        = QStringLiteral("oplog");          // 操作日志查看
const QString kActionCleanup      = QStringLiteral("cleanup");        // 工具一键清理（开灯+识别盘点，只读）
const QString kActionDamageQuery  = QStringLiteral("damage_query");   // 工具报损查询

// ── 功能菜单表（唯一真相源：导航主页卡片与侧边栏共用，按角色权限矩阵排列） ──
// key 为页面注册名时点击卡片跳转页面；为动作标识时点击卡片弹会话/对话框。
// adminOnly=true 的功能仅管理员可见（人员管理/导入导出/系统设置），
// 其余功能两种角色都开放；行序即导航主页卡片排列顺序。
struct MenuEntry { QString key; QString icon; QString label; bool adminOnly; };
static const QVector<MenuEntry>& menuEntries() {
    static const QVector<MenuEntry> entries = {
        {kActionBorrowReturn, QStringLiteral("🔄"), QStringLiteral("借用 / 归还"), false},
        {"checkin",           QStringLiteral("📦"), QStringLiteral("工具出入库"),   false},
        {kActionQuery,        QStringLiteral("🔍"), QStringLiteral("借用明细查询"), false},
        {kActionOpLog,        QStringLiteral("📋"), QStringLiteral("操作日志查看"), false},
        {"users",             QStringLiteral("👥"), QStringLiteral("人员管理"),     true},
        {"ledger",            QStringLiteral("📂"), QStringLiteral("导入导出"),     true},
        {"alerts_sys",        QStringLiteral("🚨"), QStringLiteral("系统告警"),     false},
        {"alerts_op",         QStringLiteral("📝"), QStringLiteral("操作告警"),     false},
        {"settings",          QStringLiteral("⚙️"), QStringLiteral("系统设置"),     true},
        {"tools",             QStringLiteral("🔧"), QStringLiteral("工具管理"),     false},
        {kActionCleanup,      QStringLiteral("🧹"), QStringLiteral("工具一键清理"), false},
        {kActionDamageQuery,  QStringLiteral("🧰"), QStringLiteral("工具报损"),     false},
    };
    return entries;
}

/**
 * @brief 把通信层识别清单转成页面中立的货位实况列表
 * @param result 通信层识别结果，items 为全柜货位清单
 * @return 货位实况列表，每项含位置、工具编号、置信度与协议告警类型；
 *         工具编号为空表示该货位无工具
 */
static QList<ToolService::RecogSpot> toRecogSpots(const RecognizeResult& result) {
    QList<ToolService::RecogSpot> spots;
    for (const RecognizeItem& item : result.items) {
        ToolService::RecogSpot spot;
        spot.position   = item.position;
        spot.toolCode   = item.toolId;
        spot.confidence = item.confidence;
        spot.alertType  = item.alertType;
        spots.append(spot);
    }
    return spots;
}
} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent)
    , m_topBar(nullptr), m_stack(nullptr), m_sidebar(nullptr), m_contentArea(nullptr)
    , m_loginPage(nullptr), m_userMgmtPage(nullptr)
    , m_toolMgmtPage(nullptr), m_borrowPage(nullptr), m_returnPage(nullptr)
    , m_checkinPage(nullptr), m_ledgerPage(nullptr)
    , m_alertsPage(nullptr), m_settingsPage(nullptr)
{
    setWindowTitle(QStringLiteral("智能工具柜管理系统"));
    resize(1024, 768);            // 设计基准分辨率（8 寸 1024x768 工控屏）
    setMinimumSize(640, 480);
    setupUI();
    m_stack->setCurrentIndex(0); // 登录页为首页
    updateSidebarVisibility();
}

MainWindow::~MainWindow() {}

/**
 * @brief 构建主窗口：侧边栏、页面堆栈与顶栏
 */
void MainWindow::setupUI() {
    QWidget* central = new QWidget(this);
    setCentralWidget(central);

    // 垂直布局：TopBar + 内容区(sidebar + stack)
    QVBoxLayout* mainLayout = new QVBoxLayout(central);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // ── TopBar (68px固定高度) ──
    setupTopBar();
    m_topBar->setUserAreaVisible(false);  // 初始登录页隐藏用户信息
    mainLayout->addWidget(m_topBar);

    // ── 内容区 (侧边栏 + 页面栈) ──
    m_contentArea = new QWidget();
    QHBoxLayout* contentLayout = new QHBoxLayout(m_contentArea);
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(0);

    // 左侧边栏 8寸屏适配：宽度264px配合菜单项加大
    m_sidebar = createSidebar();
    m_sidebar->setFixedWidth(264);
    contentLayout->addWidget(m_sidebar);

    // 右侧页面栈
    m_stack = new QStackedWidget();
    m_stack->setStyleSheet("background:" + StyleHelper::bgColor() + ";");

    m_loginPage     = new LoginPage();
    m_menuHomePage  = new MenuHomePage();
    m_userMgmtPage  = new UserManagementPage();
    m_toolMgmtPage  = new ToolManagementPage();
    m_borrowPage    = new ToolBorrowPage();
    m_returnPage    = new ToolReturnPage();
    m_checkinPage   = new ToolCheckinPage();
    m_ledgerPage    = new LedgerStatsPage();
    m_alertsPage    = new AlertLogsPage();
    m_settingsPage  = new SystemSettingsPage();

    // 人脸录入功能集成在人员管理页
    // 索引：0:登录 1:用户管理 2:工具管理 3:借用 4:归还 5:出入库 6:台账 7:告警 8:设置 9:功能主页
    m_stack->addWidget(m_loginPage);
    m_stack->addWidget(m_userMgmtPage);
    m_stack->addWidget(m_toolMgmtPage);
    m_stack->addWidget(m_borrowPage);
    m_stack->addWidget(m_returnPage);
    m_stack->addWidget(m_checkinPage);
    m_stack->addWidget(m_ledgerPage);
    m_stack->addWidget(m_alertsPage);
    m_stack->addWidget(m_settingsPage);     // 系统设置(索引8)
    m_stack->addWidget(m_menuHomePage);     // 功能导航主页(索引9)

    // 流程过渡遮罩页：登录强制改密弹窗期间主界面停在本页，
    // 避免弹窗间隙露出背后的登录页（闪现按键页面问题）
    m_userFlowCover = new QWidget();
    m_userFlowCover->setStyleSheet("background:" + StyleHelper::bgColor() + ";");
    m_stack->addWidget(m_userFlowCover);

    contentLayout->addWidget(m_stack, 1);
    mainLayout->addWidget(m_contentArea, 1);

    // 信号连接
    connect(m_loginPage, &LoginPage::loginSuccess, this, &MainWindow::onLoginSuccess);
    // 功能导航主页卡片点击：管理员页面名跳转/普通用户动作弹窗，统一分流
    connect(m_menuHomePage, &MenuHomePage::cardClicked, this, &MainWindow::onMenuCardClicked);
    // TopBar"主页"按钮 → 返回功能导航主页
    connect(m_topBar, &TopBar::homeClicked, this, [this] { navigateToPage("home"); });
    // 工具借用页面点击归还按钮 → 跳转工具归还页面并自动选中对应工具
    connect(m_borrowPage, &ToolBorrowPage::returnRequested, this, [this](int recordId) {
        m_returnPage->setPendingReturnRecordId(recordId);
        navigateToPage("return");
    });
    // TopBar退出按钮 → 退出整个系统（非注销）
    connect(m_topBar, &TopBar::exitSystemClicked, qApp, &QApplication::quit);
    // TopBar帮助按钮 → 全屏打开操作手册
    connect(m_topBar, &TopBar::helpClicked, this, &MainWindow::showHelpManual);
    // 侧边栏"退出登录"按钮 → 注销回登录页（保留）
    connect(m_topBar, &TopBar::logoutClicked, this, &MainWindow::onLogout);

    // 数据库备份检查定时器：每小时检查一次是否到了备份时间
    m_backupCheckTimer = new QTimer(this);
    m_backupCheckTimer->setInterval(60 * 60 * 1000);  // 1小时检查一次
    connect(m_backupCheckTimer, &QTimer::timeout, this, &MainWindow::onBackupCheckTimeout);
    m_backupCheckTimer->start();
}

/**
 * @brief 初始化顶部栏
 */
void MainWindow::setupTopBar() {
    m_topBar = new TopBar();
    m_topBar->setFixedHeight(68);
    // 版本号由页面层读配置后注入顶栏（组件层不读 AppConfig）
    m_topBar->setVersionText(AppConfig::instance().appVersion());
}

/**
 * @brief 创建侧边栏容器并装配各功能入口按钮
 * @return 侧边栏容器控件（调用方负责把它放进布局并显示）
 */
QWidget* MainWindow::createSidebar() {
    QWidget* sb = new QWidget();
    sb->setStyleSheet("background:#1a1a2e;");
    QVBoxLayout* layout = new QVBoxLayout(sb);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // 标题区 8寸屏适配：标题24px，高度76px
    QLabel* title = new QLabel(QStringLiteral("  智能工具柜"));
    title->setStyleSheet("color:white; font-size:24px; font-weight:bold; padding:20px 12px; background:#151528;");
    title->setFixedHeight(76);
    layout->addWidget(title);

    // 分隔线
    QFrame* line = new QFrame(); line->setFrameShape(QFrame::HLine);
    line->setStyleSheet("border:1px solid #2a2a4e;");
    layout->addWidget(line);

    // 导航区(可滚动)
    QScrollArea* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setStyleSheet("background:transparent; border:none;");
    QWidget* navWidget = new QWidget();
    navWidget->setStyleSheet("background:transparent;");
    m_sidebarNav = new QVBoxLayout(navWidget);
    m_sidebarNav->setContentsMargins(8, 8, 8, 8);
    m_sidebarNav->setSpacing(6);  // 6，菜单项间距加大防误触

    struct NavItem { QString id; QString label; };
    // 菜单项与功能导航主页共用 menuEntries 数据源，避免两处维护漂移；
    // 侧边栏只承载页面跳转，过滤掉动作标识类的卡片（借用/归还等弹窗入口）
    QList<NavItem> items;
    for (const auto& entry : menuEntries()) {
        bool isPage = false;
        for (const auto& pd : pageRegistry()) {
            if (pd.name == entry.key) { isPage = true; break; }
        }
        if (!isPage) continue;
        items.append({entry.key, entry.icon + " " + entry.label});
    }

    for (const auto& item : items) {
        QPushButton* btn = new QPushButton("  " + item.label);
        btn->setObjectName(item.id);
        btn->setCursor(Qt::PointingHandCursor);
        // 8寸屏适配：菜单项高度60px，字体18px，触控目标加大防误触
        btn->setMinimumHeight(60);
        btn->setStyleSheet(
            "QPushButton { color:#c0c0d0; " + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " text-align:left; padding-left:18px; "
            "border:none; border-radius:10px; background:transparent; }"
            "QPushButton:hover { background:#2a2a5e; color:white; }"
            "QPushButton[active=\"true\"] { background:#4da3ff; color:white; font-weight:bold; }"
        );
        connect(btn, &QPushButton::clicked, this, [this, id = item.id] {
            navigateToPage(id);
        });
        m_sidebarNav->addWidget(btn);
        m_navButtons.append(btn);
    }
    m_sidebarNav->addStretch();
    scroll->setWidget(navWidget);
    layout->addWidget(scroll, 1);

    return sb;
}

/**
 * @brief 按页面名称切换主显示区页面，并按角色限制可访问的页面
 * @param name 目标页面注册名（如 "tools"/"settings"），未知名称回退到工具管理页
 */
void MainWindow::showPage(const QString& name) {
    // 普通用户页面白名单：工具管理/工具出入库/系统告警/操作告警/功能导航主页
    // （与角色权限矩阵一致，卡片按角色注入；其余管理页拦截越权入口）
    bool canUseAdminPages = (m_user["role"].toString() == SC::ROLE_ADMIN);
    bool allowedForNormal = (name == "tools" || name == "home"
                             || name == "checkin"
                             || name == "alerts_sys" || name == "alerts_op");
    if (!m_user.isEmpty() && !canUseAdminPages && !allowedForNormal) {
        qInfo() << "[MainWindow] 普通用户无权访问页面:" << name << "，重定向到 tools";
        showPage("tools");
        return;
    }
    // 覆盖层遮罩切换：overlay盖住页面→切换→overlay淡出→透出新页
    int idx = 2;  // 未知名默认tools（工具管理）
    for (const auto& pd : pageRegistry()) {
        if (pd.name == name) { idx = pd.index; break; }
    }

    // 更新TopBar页面标题（标题来自页面注册表）
    // 必须在"同页只刷新"分支之前执行：系统告警/操作告警共用同一栈索引，
    // 两者互切属于同页切换，标题仍需随入口名更新
    QString pageTitle;
    for (const auto& pd : pageRegistry()) {
        if (pd.name == name) { pageTitle = pd.title; break; }
    }
    if (name == "login") {
        m_topBar->setPageTitle("");
        m_topBar->setUserAreaVisible(false);  // 登录页隐藏时间/用户名/退出
        m_topBar->setHomeButtonVisible(false);
    } else {
        m_topBar->setPageTitle(pageTitle);
        m_topBar->setUserAreaVisible(true);
        // 功能导航主页自身隐藏"主页"按钮，其余子页面显示用于返回主页
        m_topBar->setHomeButtonVisible(name != "home");
    }

    // 去掉"同页面不刷新"限制，菜单点击时即使同页面也强制refresh
    // 举一反三：所有页面都需要在菜单切换时刷新数据（可能后台数据已变化）
    bool isSamePage = (idx == m_stack->currentIndex());

    // 页面刷新统一入口（同页点击与跨页切换共用）
    auto refreshPage = [this](const QString& n) {
        if (n == "users" && m_userMgmtPage)      m_userMgmtPage->refresh();
        else if (n == "tools" && m_toolMgmtPage)      m_toolMgmtPage->refresh();
        else if (n == "borrow" && m_borrowPage)        m_borrowPage->refresh();
        else if (n == "return" && m_returnPage)        m_returnPage->refresh();
        else if (n == "checkin" && m_checkinPage)      m_checkinPage->refresh();
        else if (n == "ledger" && m_ledgerPage)        m_ledgerPage->refresh();
        // 系统告警/操作告警两个入口共用同一页面实例，按入口名注入类别后刷新
        else if ((n == "alerts_sys" || n == "alerts_op") && m_alertsPage) {
            m_alertsPage->setCategory(n == "alerts_sys"
                                      ? AlertLogsPage::Category::System
                                      : AlertLogsPage::Category::Operation);
            m_alertsPage->refresh();
        }
        else if (n == "settings" && m_settingsPage)    m_settingsPage->refresh();
        else if (n == "home")                          refreshMenuCards();
        else qWarning() << "[MainWindow] Unknown page name for refresh:" << n;
    };

    // 同页面只做refresh，不重复切换动画
    if (isSamePage) {
        // 同页面：直接refresh，不需要遮罩动画
        refreshPage(name);
        return;
    }

    // 1. 创建白色遮罩覆盖在QStackedWidget上方
    auto* overlay = new QWidget(m_stack->parentWidget());
    overlay->setGeometry(m_stack->geometry());
    overlay->setStyleSheet("background:#f0f2f5;");
    overlay->raise();
    overlay->show();

    // 2. 切换页面（被遮罩挡住，用户看不到跳变）
    m_stack->setCurrentIndex(idx);
    updateSidebarActive(name);

    // 3. 遮罩淡出→透出新页面 350ms→150ms，提升菜单切换响应速度
    auto* overlayEffect = new QGraphicsOpacityEffect(overlay);
    overlayEffect->setOpacity(1.0);
    overlay->setGraphicsEffect(overlayEffect);
    auto* fadeOut = new QPropertyAnimation(overlayEffect, "opacity");
    fadeOut->setDuration(150);
    fadeOut->setStartValue(1.0);
    fadeOut->setEndValue(0.0);
    fadeOut->setEasingCurve(QEasingCurve::OutCubic);
    connect(fadeOut, &QPropertyAnimation::finished, this, [overlay]() {
        overlay->deleteLater();
    });
    fadeOut->start(QAbstractAnimation::DeleteWhenStopped);

    // 页面数据刷新走事件队列：先让切换动画渲染出来，再执行数据库查询，避免动画被查询阻塞
    QMetaObject::invokeMethod(this, [this, name, refreshPage]() { refreshPage(name); }, Qt::QueuedConnection);
}

/**
         * @brief 高亮侧边栏中当前所在的页面
         * @param name 页面注册名，与侧边栏按钮 objectName 匹配
         */
void MainWindow::updateSidebarActive(const QString& name) {
    for (auto* btn : m_navButtons) {
        // 防御：跳过空指针（防异常构建状态下脏指针导致崩溃）
        if (!btn) continue;
        bool active = (btn->objectName() == name);
        btn->setProperty("active", active ? "true" : "false");
        btn->style()->unpolish(btn);
        btn->style()->polish(btn);
    }
}

/**
         * @brief 按登录角色刷新侧边栏可见项（角色取自当前登录用户）
         */
void MainWindow::updateSidebarVisibility() {
    // 8寸屏布局：菜单入口由功能导航主页承载，侧边栏不参与显示
    m_sidebar->setVisible(false);
    for (auto* btn : m_navButtons) {
        QString id = btn->objectName();
        const QString role = m_user["role"].toString();
        // 仅管理员可进入管理页面；普通用户按普通用户菜单显示
        bool canUseAdminPages = (role == SC::ROLE_ADMIN);
        bool show;
        if (canUseAdminPages) {
            show = (id == "tools" || id == "alerts_sys" || id == "alerts_op")
                || (id == "users" || id == "checkin" || id == "ledger"
                     || id == "settings");
        } else {
            // 普通用户页面白名单与 showPage 保持一致（侧边栏当前整体隐藏，仅保持语义一致）
            show = (id == "tools" || id == "checkin"
                     || id == "alerts_sys" || id == "alerts_op");
        }
        btn->setVisible(show);
    }
}

/**
 * @brief 注入边缘机通信服务并把识别结果适配转发出入库页
 * @param svc 边缘机通信服务（main.cpp 创建，本窗口不持有生命周期）
 * @note  分层适配：通信层类型（RecognizeResult）在本类转成页面中立结构 RecogSpot，
 *        页面不直接包含通信层头文件；心跳在线状态同样转发出入库页显示
 */
void MainWindow::setEdgeService(EdgeService* svc) {
    m_edgeService = svc;
    if (!m_edgeService || !m_checkinPage) return;

    // 页面请求识别 → 通信层发起（离线/写入失败时回传空串，页面走拒绝分支）
    connect(m_checkinPage, &ToolCheckinPage::recognitionRequested, this, [this]() {
        const QString requestId = m_edgeService->requestRecognize();
        m_checkinPage->onRecognitionStarted(requestId);
    });

    // 识别成功 → 转页面中立结构转发
    // 以下几条连接一律以出入库页为接收对象（context）：页面销毁时 Qt 自动断开，
    // 避免识别/开箱结果晚到时打进已销毁的页面
    connect(m_edgeService, &EdgeService::recognizeFinished, m_checkinPage,
        [this](const QString& requestId, const RecognizeResult& result) {
            // 工具编号为空即货位无工具；alertType 一并转发，misplaced 参与单据比对判定与错放提示
            m_checkinPage->onRecognitionResult(requestId, toRecogSpots(result));
        });

    // 识别失败（超时/离线/补发放弃） → 透传原因
    connect(m_edgeService, &EdgeService::recognizeFailed, m_checkinPage,
        [this](const QString& requestId, const QString& reason) {
            m_checkinPage->onRecognitionFailed(requestId, reason);
        });

    // 识别请求超时（链路通但重发3次无回应/恢复补发仍失败）→ 落一条通信故障系统告警
    connect(m_edgeService, &EdgeService::recognizeTimeout, this,
        [this](const QString& requestId) {
            AlertService().recordRecognizeTimeout(requestId);
        });

    // 链路心跳状态变化 → 转发出入库页显示（等待期间掉线，页面能立刻跟着变）；
    // 由在线翻转为离线时落一条通信中断告警（翻转时刻才触发，天然去重；恢复不告警）
    connect(m_edgeService, &EdgeService::onlineChanged, m_checkinPage, [this](bool online) {
        if (!online) {
            AlertService().recordEdgeOffline();
        }
        m_checkinPage->onEdgeOnlineChanged(online);
    });

    // 页面请求开箱 → 通信层发起（离线/写入失败时回传空串，页面走拒绝分支）
    connect(m_checkinPage, &ToolCheckinPage::openRequested, this, [this]() {
        const QString requestId = m_edgeService->requestOpen();
        m_checkinPage->onOpenStarted(requestId);
    });
    connect(m_edgeService, &EdgeService::openFinished, m_checkinPage,
        [this](const QString& requestId, const OpenResult& result) {
            m_checkinPage->onOpenFinished(requestId, result.success, result.message);
        });
    connect(m_edgeService, &EdgeService::openFailed, m_checkinPage,
        [this](const QString& requestId, const QString& reason) {
            m_checkinPage->onOpenFailed(requestId, reason);
        });

    // IO 板关柜信号（close_ack，由模拟器一并模拟 IO 板代答）：页面据此发起核对或提示重新关柜
    connect(m_edgeService, &EdgeService::cabinetCloseResult, m_checkinPage,
        [this](const QString& requestId, bool success, const QString& message) {
            m_checkinPage->onCabinetCloseResult(requestId, success, message);
        });

    // 补发当前在线状态，避免页面订阅前边缘机已在线导致初始误判离线（开箱闸门误拒）
    m_checkinPage->onEdgeOnlineChanged(m_edgeService->isOnline());

    // 摄像头自检状态相对上一帧变化 → 落一条告警（协议3.4；恢复也记，内容注明）
    connect(m_edgeService, &EdgeService::cameraStatusChanged, this,
        [this](const QString& cameraId, const QString& oldStatus, const QString& newStatus) {
            AlertService().recordCameraStatusChanged(cameraId, oldStatus, newStatus);
        });
}

/**
 * @brief 设置当前登录用户，并刷新顶栏信息与侧边栏可见项
 * @param user 用户结果对象（含 realName/role 等字段）
 */
void MainWindow::setCurrentUser(const QJsonObject& user) {
    m_user = user;
    // 用户信息仅在TopBar显示，侧边栏不重复展示
    m_topBar->setUserName(user["realName"].toString());

    updateSidebarVisibility();
}

/**
         * @brief 登录成功处理：按角色进入对应首页
         * @param user 登录用户信息
         */
void MainWindow::onLoginSuccess(const QJsonObject& user) {
    // 防重入：强制改密弹窗打开期间loginSuccess再次到达（如刷脸自动登录重复触发），
    // 直接忽略，杜绝同一登录流程叠出两个弹窗、或弹窗与登录页叠加
    if (m_loginFlowBusy) {
        qInfo() << "[MainWindow] 忽略重复loginSuccess：登录过渡流程进行中";
        return;
    }
    m_loginFlowBusy = true;

    // 登录成功后确保摄像头已关闭（多一层保险，避免摄像头一直开着）
    m_loginPage->stopFaceRecognitionPublic();

    // 硬性前置条件（第一个UI动作）：先离开登录页切到中性遮罩页，之后才允许出现任何弹窗。
    // 结构性保证"登录页"与"强制改密弹窗"互斥：弹窗只可能出现在遮罩页之上，
    // 不存在登录页与弹窗叠加的路径。
    if (m_userFlowCover) m_stack->setCurrentWidget(m_userFlowCover);
    m_sidebar->setVisible(false);

    setCurrentUser(user);
    m_borrowPage->setUser(user);
    m_returnPage->setUser(user);
    // 出入库页面设置当前用户（出入库记录写入正确操作人）
    m_checkinPage->setUser(user);
    // 告警日志页面设置当前用户（忽略按钮权限控制）
    m_alertsPage->setUser(user);
    // 登录成功后刷新TopBar版本号显示（页面层读配置后注入）
    m_topBar->setVersionText(AppConfig::instance().appVersion());

    // 初始密码用户必须先自设新密码才能继续（管理员同样适用）
    // 校验不通过或主动退出登录时，一律回到登录页
    if (user["mustChangePwd"].toInt() == 1) {
        // 首次登录强制改密：初始口令是公开默认值，不显示也不校验原口令输入框
        ForceChangePasswordDialog dlg(user["userId"].toInt(),
                                      user["realName"].toString(), false, this);
        if (dlg.exec() != QDialog::Accepted) {
            m_loginFlowBusy = false;  // 先解锁再注销，否则注销后的自动刷脸登录会被本锁拦死
            onLogout();
            return;
        }
    }

    const QString role = user["role"].toString();
    const bool isAdmin = (role == SC::ROLE_ADMIN);
    // 登录分流埋点：排查登录类问题先看这行日志即可定位实际走的分支
    // （措辞避开日志敏感词过滤列表，保证落盘可见）
    qInfo() << "[MainWindow] 登录分流: 姓名=" << user["realName"].toString()
            << "角色=" << role << "管理权限=" << (isAdmin ? QStringLiteral("是") : QStringLiteral("否"));
    // 未知角色（含空值）按普通用户收敛，与权限守卫保持一致，避免分流与菜单判定不一致
    if (!isAdmin && role != SC::ROLE_USER) {
        qWarning() << "[MainWindow] 未知角色按普通用户处理:" << role;
    }

    m_loginFlowBusy = false;
    // 两类角色都进入功能导航主页，卡片由 refreshMenuCards 按角色注入
    enterMenuHomePage();
}

/**
 * @brief 进入功能导航主页：侧边栏该显示哪些项定下来之后再切页（遮罩过渡态在此结束）
 * @note 卡片内容由 refreshMenuCards 按当前登录角色注入；注销由 TopBar 注销按钮承担
 */
void MainWindow::enterMenuHomePage() {
    updateSidebarVisibility();
    showPage("home");
    emit userLoggedIn(m_user);
}

/**
 * @brief 按当前登录角色刷新导航主页：欢迎语与功能卡片
 * @note 卡片按角色权限矩阵从统一菜单表注入：管理员12张、普通用户9张
 *       （人员管理/导入导出/系统设置仅管理员可见）
 */
void MainWindow::refreshMenuCards() {
    if (!m_menuHomePage) return;
    m_menuHomePage->setUserName(m_user["realName"].toString());

    const bool adminSide = (m_user["role"].toString() == SC::ROLE_ADMIN);
    QList<MenuHomePage::MenuCard> cards;
    for (const auto& entry : menuEntries()) {
        // adminOnly 的功能仅管理员可见；普通用户的页面访问权由 showPage 白名单统一守卫
        if (entry.adminOnly && !adminSide) continue;
        cards.append({entry.key, entry.icon, entry.label});
    }
    m_menuHomePage->setCards(cards);

    // 顶部常驻统计条：按现行代码口径（总数=在库+借出+待入库+出库，不含维护中）
    const QJsonObject stats = db::ToolDAO().getToolStats(AppConfig::instance().localMachineGroupId());
    m_menuHomePage->setStatsText(QStringLiteral("共 %1 个工具 · 已借出 %2 · 在库 %3")
        .arg(stats["totalCount"].toInt())
        .arg(stats["borrowedCount"].toInt())
        .arg(stats["inStockCount"].toInt()));
}

/**
 * @brief 功能导航主页卡片点击分流
 * @param key 卡片标识：动作标识弹出对应会话/明细/日志/盘点对话框（两种角色共用）；
 *            页面注册名走统一跳转链路（能不能进由 showPage 白名单判断）
 */
void MainWindow::onMenuCardClicked(const QString& key) {
    if (key == kActionBorrowReturn) { startCabinetSession(); return; }
    if (key == kActionQuery)        { showUserBorrowDetail(); return; }
    if (key == kActionOpLog)        { showUserOperationLog(); return; }
    if (key == kActionCleanup)      { startToolCleanup(); return; }
    if (key == kActionDamageQuery)  { showDamageQuery(); return; }
    navigateToPage(key);  // 页面注册名：走统一跳转链路（刷新/遮罩动画、按角色限制可访问页面）
}

/**
 * @brief 启动普通用户开柜借用/归还会话
 * @note 会话为全屏模态对话框，结束后回到功能导航主页（页面常驻栈中）；
 *       会话内顶栏点"注销"时先结束会话，再由主窗口执行注销回登录页
 */
void MainWindow::startCabinetSession() {
    CabinetSessionDialog session(m_user, this);
    connect(&session, &CabinetSessionDialog::logoutRequested, this, &MainWindow::onLogout);
    session.setEdgeService(m_edgeService);
    // 识别/开箱结果经 MainWindow 适配层转换后转发给会话（复用对出入库页的同款转换方式，
    // 会话不直接包含通信层类型；识别结果先在中转层转成页面中立结构 RecogSpot）
    if (m_edgeService) {
        connect(m_edgeService, &EdgeService::recognizeFinished, &session,
            [this, &session](const QString& requestId, const RecognizeResult& result) {
                session.onRecognitionResult(requestId, toRecogSpots(result));
            });
        connect(m_edgeService, &EdgeService::recognizeFailed, &session,
            [this, &session](const QString& requestId, const QString& reason) {
                session.onRecognitionFailed(requestId, reason);
            });
        connect(m_edgeService, &EdgeService::openFinished, &session,
            [this, &session](const QString& requestId, const OpenResult& result) {
                session.onOpenFinished(requestId, result.success, result.message);
            });
        connect(m_edgeService, &EdgeService::openFailed, &session,
            [this, &session](const QString& requestId, const QString& reason) {
                session.onOpenFailed(requestId, reason);
            });
        connect(m_edgeService, &EdgeService::onlineChanged, &session,
            [this, &session](bool online) { session.onEdgeOnlineChanged(online); });
        // IO 板关柜信号（close_ack，由模拟器一并模拟 IO 板代答）：会话按柜门是否关到位发起核对或提示重新关柜
        connect(m_edgeService, &EdgeService::cabinetCloseResult, &session,
            [this, &session](const QString& requestId, bool success, const QString& message) {
                session.onCabinetCloseResult(requestId, success, message);
            });
    }
    session.startSession();
}

/**
 * @brief 弹出当前用户借用明细对话框（普通用户"查询"卡片，全屏模态触屏风格）
 * @note 展示该用户全部借用记录（当前借用在前），关闭后停留在功能导航主页；
 *       数据源 RecordDAO::findBorrowsByUser（DAO层现成接口，零新增SQL）；
 *       顶部挂管理员同款TopBar（页面标题由顶栏承载，页内不再重复放大标题）
 */
void MainWindow::showUserBorrowDetail() {
    db::RecordDAO dao;
    const QList<BorrowRecord> records = dao.findBorrowsByUser(m_user["userId"].toInt(), 200);

    // 统计：当前借用件数（借用中/已逾期）+ 累计借用次数
    int activeCount = 0;
    for (const auto& r : records) {
        if (r.status == SC::RECORD_BORROWING || r.status == SC::RECORD_OVERDUE) activeCount++;
    }

    QDialog dlg(this);
    dlg.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg.setModal(true);
    dlg.setStyleSheet(StyleHelper::dialogBackground());

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(40, 28, 40, 36);
    lay->setSpacing(14);

    // 顶部管理员同款顶栏（页面标题/时钟/用户信息/主页/注销）
    attachDialogTopBar(&dlg, QStringLiteral("借用明细"));

    // 统计行
    auto* statLabel = new QLabel(QStringLiteral("当前 %1 件 · 累计 %2 次")
                                     .arg(activeCount).arg(records.size()));
    statLabel->setAlignment(Qt::AlignCenter);
    statLabel->setStyleSheet(QString("font-size: 17px; color: %1; background: transparent;")
                                 .arg(StyleHelper::textSecondary()));
    lay->addWidget(statLabel);

    // 明细表格
    auto* table = new QTableWidget();
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels({QStringLiteral("借用时间"), QStringLiteral("工具名称"),
                                      QStringLiteral("工具编号"), QStringLiteral("数量"),
                                      QStringLiteral("预计归还"), QStringLiteral("状态")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(false);
    table->setStyleSheet(
        "QTableWidget { background:white; border:1px solid #e0e0e0; border-radius:10px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontInput) + " color:#333; gridline-color:#eee; }"
        "QHeaderView::section { background:#f5f6f8; color:#999; " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " font-weight:600;"
        "  border:none; border-bottom:1px solid #e0e0e0; padding:10px 6px; }"
        "QTableWidget::item { padding:8px 6px; }");
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(46);  // 触屏行高
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);   // 工具名称撑满
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Fixed);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::ResizeToContents);
    table->setColumnWidth(0, 170);
    table->setRowCount(records.size());
    for (int i = 0; i < records.size(); ++i) {
        const BorrowRecord& r = records.at(i);
        table->setItem(i, 0, new QTableWidgetItem(r.borrowTime.toString(SC::DATE_TIME_FORMAT)));
        table->setItem(i, 1, new QTableWidgetItem(r.toolName));
        table->setItem(i, 2, new QTableWidgetItem(r.toolCode));
        table->setItem(i, 3, new QTableWidgetItem(QString::number(r.quantity)));
        table->setItem(i, 4, new QTableWidgetItem(r.expectReturnTime.toString(SC::DATE_TIME_FORMAT)));

        // 状态列：中文+配色（借用中蓝/已逾期红/已归还绿）
        QString statusText;
        QString statusColor;
        if (r.status == SC::RECORD_BORROWING) { statusText = "借用中"; statusColor = StyleHelper::primaryColor(); }
        else if (r.status == SC::RECORD_OVERDUE)  { statusText = "已逾期"; statusColor = "#ff4d4f"; }
        else if (r.status == SC::RECORD_RETURNED) { statusText = "已归还"; statusColor = StyleHelper::successColor(); }
        else                              { statusText = r.status; statusColor = StyleHelper::textSecondary(); }
        auto* statusItem = new QTableWidgetItem(statusText);
        statusItem->setForeground(QColor(statusColor));
        statusItem->setFont(QFont(QString(), -1, QFont::Bold));
        table->setItem(i, 5, statusItem);
    }
    if (records.isEmpty()) {
        auto* emptyLabel = new QLabel(QStringLiteral("暂无借用记录"));
        emptyLabel->setAlignment(Qt::AlignCenter);
        emptyLabel->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " color: %1; background: transparent; padding: 24px;")
                                      .arg(StyleHelper::textSecondary()));
        lay->addWidget(emptyLabel);
    }
    lay->addWidget(table, 1);

    // 关闭按钮（大，触屏友好）
    auto* closeBtn = new QPushButton(QStringLiteral("关  闭"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: white; border: none; border-radius: 12px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + " font-weight: 700; min-height: 56px; min-width: 260px; }"
        "QPushButton:hover { background: %2; }"
    ).arg(StyleHelper::primaryColor(), StyleHelper::primaryHover()));
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignCenter);

    UiFit::showFullScreenFit(&dlg, this);
    dlg.exec();
}

/**
 * @brief 工具一键清理：不开柜门，先开灯、再请求识别，弹当前盘点结果（只读不写库）
 * @note 前置闸门=边缘机在线且8路相机正常；失败均只提示不写库；
 *       盘点以全货位基线为准，识别清单逐货位比对，统计按现行代码口径（在库+借出+待入库+出库）
 */
void MainWindow::startToolCleanup() {
    if (!m_edgeService) {
        MessageDialog::showWarning(this, QStringLiteral("边缘机连接已断开，无法盘点。请检查连接后重试。"));
        return;
    }
    if (!m_edgeService->isOnline()) {
        MessageDialog::showWarning(this, QStringLiteral("边缘机连接已断开，无法盘点。请检查连接后重试。"));
        return;
    }
    if (!m_edgeService->allCamerasOk()) {
        MessageDialog::showWarning(this, QStringLiteral("摄像头状态异常，禁止盘点：请先确认所有摄像头正常。"));
        return;
    }

    // 进度对话框（非模态，用 exec 的局部事件循环会挡住信号，故用 show + 完成/失败后 accept）
    auto* dlg = new QDialog(this);
    dlg->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg->setModal(true);
    dlg->setStyleSheet(StyleHelper::dialogBackground());
    auto* lay = new QVBoxLayout(dlg);
    lay->setContentsMargins(40, 40, 40, 40);
    lay->setSpacing(20);
    auto* title = new QLabel(QStringLiteral("工具一键清理"));
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " font-weight:700; color:%1;")
                             .arg(StyleHelper::textColor()));
    lay->addWidget(title);
    auto* status = new QLabel(QStringLiteral("正在开启柜内照明，请稍候…"));
    status->setAlignment(Qt::AlignCenter);
    status->setWordWrap(true);
    status->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " color:%1;")
                              .arg(StyleHelper::textSecondary()));
    lay->addWidget(status, 1);

    // 用 shared_ptr 管理状态，保证晚到的信号在对话框关闭后不悬垂
    auto state = std::make_shared<QString>();      // 当前灯光请求编号
    auto recogId = std::make_shared<QString>();    // 当前识别请求编号
    auto finished = std::make_shared<bool>(false);

    auto fail = [dlg, status, finished](const QString& reason) {
        if (*finished) return;
        *finished = true;
        status->setText(reason);
        status->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " color:#ff4d4f;"));
        QTimer::singleShot(1600, dlg, [dlg] { dlg->accept(); });
    };

    // 识别完成 → 比对并展示盘点结果
    auto onRecognized = [this, dlg, lay, status, finished, recogId](const QString& id, const RecognizeResult& result) {
        if (*finished || recogId->isEmpty() || id != *recogId) return;
        *finished = true;

        // 识别清单：货位 → 识别到的工具编号（空串=货位无工具）
        QHash<QString, QString> spotted;
        for (const RecognizeItem& item : result.items)
            spotted.insert(item.position, item.toolId);

        // 全货位基线（含空位），按机组隔离
        db::ToolDAO toolDao;
        const int groupId = AppConfig::instance().localMachineGroupId();
        const QJsonArray baseline = toolDao.findAllRegisteredPositions(groupId);

        int inStockCount = 0;
        int borrowedCount = 0;
        QStringList missingRows;   // 库内在库、柜内识别为空
        QStringList borrowedRows;  // 库内借出、确认不在柜
        for (const QJsonValue& v : baseline) {
            const QJsonObject row = v.toObject();
            const QString pos = common::formatPosition(row["cabinetName"].toString(),
                                                        row["layer"].toString(),
                                                        row["position"].toString());
            const QString expectedCode = row["toolCode"].toString();
            const QString toolName = row["toolName"].toString();
            const QString seenCode = spotted.value(pos);

            if (!expectedCode.isEmpty() && !seenCode.isEmpty()) {
                // 库内在库且柜内识别到：匹配才算在库（编号不一致也记异常）
                if (expectedCode == seenCode) {
                    ++inStockCount;
                } else {
                    missingRows << QStringLiteral("%1：库内 %2，柜内 %3")
                                   .arg(pos, expectedCode, seenCode);
                }
            } else if (!expectedCode.isEmpty() && seenCode.isEmpty()) {
                missingRows << QStringLiteral("%1：%2（%3）未在柜内识别到")
                               .arg(pos, toolName, expectedCode);
            } else if (expectedCode.isEmpty() && !seenCode.isEmpty()) {
                // 库内该货位空、柜内识别到工具：错放/未登记，记录异常
                missingRows << QStringLiteral("%1：柜内出现 %2，库内该货位为空")
                               .arg(pos, seenCode);
            }
        }
        // 借出中的工具（不在柜，属正常）：列出借用人
        const QJsonArray borrowedPositions = toolDao.findBorrowedOutPositions(groupId);
        for (const QJsonValue& v : borrowedPositions) {
            const QJsonObject row = v.toObject();
            const QString pos = common::formatPosition(row["cabinetName"].toString(),
                                                        row["layer"].toString(),
                                                        row["position"].toString());
            const QString toolCode = row["toolCode"].toString();
            ++borrowedCount;
            QString borrower = QStringLiteral("未知");
            const QJsonArray recs = db::RecordDAO().findByToolId(row["toolId"].toInt(), 1);
            if (!recs.isEmpty())
                borrower = recs.first().toObject()["user_name"].toString();
            if (borrower.isEmpty()) borrower = QStringLiteral("未知");
            borrowedRows << QStringLiteral("%1：%2（%3）— %4")
                            .arg(pos, row["toolName"].toString(), toolCode, borrower);
        }

        // 关闭灯光（失败不影响结果展示）
        m_edgeService->requestLight(false);

        // 用表格展示盘点结果（在库/借出统计 + 异常明细）
        status->setText(QStringLiteral("盘点完成（只读，未修改任何数据）"));
        auto* table = new QTableWidget();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setAlternatingRowColors(false);
        table->verticalHeader()->setVisible(false);
        table->verticalHeader()->setDefaultSectionSize(46);
        table->setStyleSheet(
            "QTableWidget { background:white; border:1px solid #e0e0e0; border-radius:10px;"
            "  " + StyleHelper::fontSize(StyleHelper::Token::FontInput) + " color:#333; gridline-color:#eee; }"
            "QHeaderView::section { background:#f5f6f8; color:#999; " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " font-weight:600;"
            "  border:none; border-bottom:1px solid #e0e0e0; padding:10px 6px; }");
        table->setColumnCount(1);
        table->setHorizontalHeaderLabels({QStringLiteral("盘点明细")});
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);

        QStringList rows;
        rows << QStringLiteral("当前在库 %1 件，已借出 %2 件，工具总数 %3 件")
                .arg(inStockCount).arg(borrowedCount).arg(inStockCount + borrowedCount);
        rows << QStringLiteral("异常货位 %1 处（仅展示，未修改任何数据）").arg(missingRows.size());
        rows.append(missingRows);
        if (!borrowedRows.isEmpty()) {
            rows << QStringLiteral("— 借出工具与借用人 —");
            rows.append(borrowedRows);
        }
        table->setRowCount(rows.size());
        for (int i = 0; i < rows.size(); ++i)
            table->setItem(i, 0, new QTableWidgetItem(rows.at(i)));
        lay->addWidget(table, 1);

        auto* closeBtn = new QPushButton(QStringLiteral("关  闭"));
        closeBtn->setCursor(Qt::PointingHandCursor);
        closeBtn->setStyleSheet(QString(
            "QPushButton { background: %1; color: white; border: none; border-radius: 12px;"
            "  " + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + " font-weight: 700; min-height: 56px; }")
            .arg(StyleHelper::primaryColor()));
        connect(closeBtn, &QPushButton::clicked, dlg, &QDialog::accept);
        lay->addWidget(closeBtn, 0, Qt::AlignCenter);
        dlg->adjustSize();
    };

    // 灯光成功 → 发识别请求
    connect(m_edgeService, &EdgeService::lightFinished, dlg,
            [this, dlg, status, state, recogId, finished, fail, onRecognized](const QString& id, const LightResult& r) {
                if (*finished || state->isEmpty() || id != *state) return;
                if (!r.success) {
                    fail(QStringLiteral("柜内灯光开启失败：%1").arg(r.message));
                    return;
                }
                status->setText(QStringLiteral("照明已开启，正在请求柜内识别…"));
                *recogId = m_edgeService->requestRecognize();
                if (recogId->isEmpty())
                    fail(QStringLiteral("识别请求未能发出，请检查边缘机连接后重试。"));
            });
    connect(m_edgeService, &EdgeService::lightFailed, dlg,
            [state, fail](const QString& id, const QString& reason) {
                if (!state->isEmpty() && !id.isEmpty() && id != *state) return;
                fail(reason);
            });
    connect(m_edgeService, &EdgeService::recognizeFinished, dlg, onRecognized);
    connect(m_edgeService, &EdgeService::recognizeFailed, dlg,
            [recogId, fail](const QString& id, const QString& reason) {
                if (!recogId->isEmpty() && !id.isEmpty() && id != *recogId) return;
                fail(reason);
            });

    UiFit::showFullScreenFit(dlg, this);
    *state = m_edgeService->requestLight(true);
    if (state->isEmpty())
        fail(QStringLiteral("灯光控制请求未能发出，请检查边缘机连接后重试。"));
    dlg->exec();
    delete dlg;
}

/**
 * @brief 弹出工具报损查询对话框（所有角色可进，展示全部打标为报损的借用记录）
 * @note 数据源 RecordDAO::findBorrowsByPurpose(damage)，按借用时间倒序；
 *       每行展示工具名/编号/位置/打标人/用途，只读，不做写库操作
 */
void MainWindow::showDamageQuery() {
    db::RecordDAO dao;
    const QList<BorrowRecord> records = dao.findBorrowsByPurpose(SC::PURPOSE_DAMAGE, 200);

    QDialog dlg(this);
    dlg.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg.setModal(true);
    dlg.setStyleSheet(StyleHelper::dialogBackground());

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(40, 28, 40, 36);
    lay->setSpacing(14);
    attachDialogTopBar(&dlg, QStringLiteral("工具报损"));

    auto* statLabel = new QLabel(QStringLiteral("共 %1 件报损工具").arg(records.size()));
    statLabel->setAlignment(Qt::AlignCenter);
    statLabel->setStyleSheet(QString("font-size: 17px; color: %1; background: transparent;")
                                 .arg(StyleHelper::textSecondary()));
    lay->addWidget(statLabel);

    auto* table = new QTableWidget();
    table->setColumnCount(6);
    table->setHorizontalHeaderLabels({QStringLiteral("借用时间"), QStringLiteral("工具名称"),
                                      QStringLiteral("工具编号"), QStringLiteral("规格"),
                                      QStringLiteral("打标人"), QStringLiteral("用途")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setAlternatingRowColors(false);
    table->setStyleSheet(
        "QTableWidget { background:white; border:1px solid #e0e0e0; border-radius:10px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontInput) + " color:#333; gridline-color:#eee; }"
        "QHeaderView::section { background:#f5f6f8; color:#999; " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " font-weight:600;"
        "  border:none; border-bottom:1px solid #e0e0e0; padding:10px 6px; }"
        "QTableWidget::item { padding:8px 6px; }");
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(46);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->setRowCount(records.size());
    for (int i = 0; i < records.size(); ++i) {
        const BorrowRecord& r = records.at(i);
        table->setItem(i, 0, new QTableWidgetItem(r.borrowTime.toString(SC::DATE_TIME_FORMAT)));
        table->setItem(i, 1, new QTableWidgetItem(r.toolName));
        table->setItem(i, 2, new QTableWidgetItem(r.toolCode));
        table->setItem(i, 3, new QTableWidgetItem(r.toolSpec));
        table->setItem(i, 4, new QTableWidgetItem(r.realName.isEmpty() ? r.userName : r.realName));
        table->setItem(i, 5, new QTableWidgetItem(QStringLiteral("报损")));
    }
    if (records.isEmpty()) {
        auto* emptyLabel = new QLabel(QStringLiteral("暂无报损工具"));
        emptyLabel->setAlignment(Qt::AlignCenter);
        emptyLabel->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " color: %1; background: transparent; padding: 24px;")
                                      .arg(StyleHelper::textSecondary()));
        lay->addWidget(emptyLabel);
    }
    lay->addWidget(table, 1);

    auto* closeBtn = new QPushButton(QStringLiteral("关  闭"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: white; border: none; border-radius: 12px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + " font-weight: 700; min-height: 56px; min-width: 260px; }"
        "QPushButton:hover { background: %2; }"
    ).arg(StyleHelper::primaryColor(), StyleHelper::primaryHover()));
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignCenter);

    UiFit::showFullScreenFit(&dlg, this);
    dlg.exec();
}

/**
 * @brief 弹出操作日志对话框（普通用户"操作日志"卡片，全屏模态触屏风格）
 * @note 展示系统全部操作日志（按时间倒序取最近200条），列：时间/类型/内容/操作人；
 *       数据源 RecordDAO::findOperationLogsAll（DAO层现成接口）；
 *       顶部挂管理员同款TopBar（页面标题由顶栏承载，页内不再重复放大标题）
 */
void MainWindow::showUserOperationLog() {
    db::RecordDAO dao;
    const QJsonObject result = dao.findOperationLogsAll(1, 200);
    const QJsonArray list = result["list"].toArray();

    QDialog dlg(this);
    dlg.setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg.setModal(true);
    dlg.setStyleSheet(StyleHelper::dialogBackground());

    auto* lay = new QVBoxLayout(&dlg);
    lay->setContentsMargins(40, 28, 40, 36);
    lay->setSpacing(14);

    // 顶部管理员同款顶栏（页面标题/时钟/用户信息/主页/注销）
    attachDialogTopBar(&dlg, QStringLiteral("操作日志"));

    // 统计行
    auto* statLabel = new QLabel(QStringLiteral("共 %1 条操作")
                                     .arg(list.size()));
    statLabel->setAlignment(Qt::AlignCenter);
    statLabel->setStyleSheet(QString("font-size: 17px; color: %1; background: transparent;")
                                 .arg(StyleHelper::textSecondary()));
    lay->addWidget(statLabel);

    // 操作日志表格：时间/类型/内容/操作人
    auto* table = new QTableWidget();
    table->setColumnCount(4);
    table->setHorizontalHeaderLabels({QStringLiteral("时间"), QStringLiteral("类型"),
                                      QStringLiteral("内容"), QStringLiteral("操作人")});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setStyleSheet(
        "QTableWidget { background:white; border:1px solid #e0e0e0; border-radius:10px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontInput) + " color:#333; gridline-color:#eee; }"
        "QHeaderView::section { background:#f5f6f8; color:#999; " + StyleHelper::fontSize(StyleHelper::Token::FontBody) + " font-weight:600;"
        "  border:none; border-bottom:1px solid #e0e0e0; padding:10px 6px; }"
        "QTableWidget::item { padding:8px 6px; }");
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(46);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);   // 内容撑满
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);  // 时间自适应,麒麟固定宽会截断
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    table->setRowCount(list.size());
    for (int i = 0; i < list.size(); ++i) {
        const QJsonObject r = list.at(i).toObject();
        // 时间简化显示：ISO原串"2026-10-16T17:04:58" → "2026-10-16 17:04"
        // 去掉T与秒，与出入库记录页风格统一；解析失败回退原串
        QDateTime dt = QDateTime::fromString(r["createdAt"].toString(), Qt::ISODate);
        if (!dt.isValid()) dt = QDateTime::fromString(r["createdAt"].toString(), Qt::ISODateWithMs);
        QString time = dt.isValid() ? dt.toString(SC::DATE_TIME_FORMAT)
                                    : r["createdAt"].toString();
        table->setItem(i, 0, new QTableWidgetItem(time));

        // 类型中文文案+配色（入库绿/出库红/借用橙/归还蓝，未知类型显示原始值）
        const QString type = r["type"].toString();
        auto* typeItem = new QTableWidgetItem(common::operationTypeText(type));
        typeItem->setForeground(QColor(common::operationTypeColor(type)));
        table->setItem(i, 1, typeItem);

        table->setItem(i, 2, new QTableWidgetItem(r["content"].toString()));
        table->setItem(i, 3, new QTableWidgetItem(r["realName"].toString()));
    }
    if (list.isEmpty()) {
        auto* emptyLabel = new QLabel(QStringLiteral("暂无操作日志"));
        emptyLabel->setAlignment(Qt::AlignCenter);
        emptyLabel->setStyleSheet(QString("" + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + " color: %1; background: transparent; padding: 24px;")
                                      .arg(StyleHelper::textSecondary()));
        lay->addWidget(emptyLabel);
    }
    lay->addWidget(table, 1);

    // 关闭按钮
    auto* closeBtn = new QPushButton(QStringLiteral("关  闭"));
    closeBtn->setCursor(Qt::PointingHandCursor);
    closeBtn->setStyleSheet(QString(
        "QPushButton { background: %1; color: white; border: none; border-radius: 12px;"
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + " font-weight: 700; min-height: 56px; min-width: 260px; }"
        "QPushButton:hover { background: %2; }" 
    ).arg(StyleHelper::primaryColor(), StyleHelper::primaryHover()));
    connect(closeBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
    lay->addWidget(closeBtn, 0, Qt::AlignCenter);

    UiFit::showFullScreenFit(&dlg, this);
    dlg.exec();
}

/**
 * @brief 给全屏对话框挂管理员同款顶栏（复用TopBar组件，普通用户子界面头部统一）
 * @param dlg 目标全屏对话框（主布局为QVBoxLayout，顶栏插入第0行）
 * @param title 顶栏页面标题
 * @return 创建的TopBar指针
 * @note 信号语义与主窗口一致：主页=关闭对话框回功能主页；
 *       注销=关闭对话框后注销回登录页；退出=结束整个程序；帮助=全屏打开操作手册
 */
TopBar* MainWindow::attachDialogTopBar(QDialog* dlg, const QString& title) {
    TopBar* topBar = new TopBar(dlg);
    topBar->setFixedHeight(68);
    topBar->setPageTitle(title);
    topBar->setUserAreaVisible(true);
    topBar->setHomeButtonVisible(true);
    topBar->setUserName(m_user["realName"].toString());
    topBar->setVersionText(AppConfig::instance().appVersion());
    if (auto* lay = qobject_cast<QVBoxLayout*>(dlg->layout())) {
        lay->insertWidget(0, topBar);
    }
    connect(topBar, &TopBar::homeClicked, dlg, &QDialog::accept);
    connect(topBar, &TopBar::logoutClicked, dlg, [this, dlg] {
        dlg->reject();
        onLogout();
    });
    connect(topBar, &TopBar::exitSystemClicked, qApp, &QApplication::quit);
    connect(topBar, &TopBar::helpClicked, dlg, [dlg] {
        HelpManualDialog manual(dlg);
        UiFit::showFullScreenFit(&manual, dlg);
        manual.exec();
    });
    return topBar;
}

/**
 * @brief 全屏打开内置HTML操作手册（系统框架图与各功能操作说明）
 * @note 手册HTML编译进程序资源，管理员与普通用户均可在顶栏"帮助"按钮打开
 */
void MainWindow::showHelpManual() {
    HelpManualDialog dlg(this);
    UiFit::showFullScreenFit(&dlg, this);
    dlg.exec();
}

/**
 * @brief 注销处理：回到登录页并停止人脸识别
 */
void MainWindow::onLogout() {
    m_user = QJsonObject();
    // 顶栏恢复未登录显示，侧边栏不展示用户信息故无需处理
    m_topBar->setUserName(QStringLiteral("未登录"));
    m_topBar->setHomeButtonVisible(false);  // 注销回登录页后隐藏"主页"按钮
    updateSidebarVisibility();
  // 退出登录必须重置LoginPage所有状态
    // 否则残留"身份验证通过"、张三识别信息、m_autoJumpTimer未停等问题
    m_loginPage->resetPageState();
    // 注销必须可靠回到登录刷脸页：直接切索引，
    // ⚠ 不可动：绕开showPage的遮罩/动画/异步刷新链路（规避偶发不切换停留原页的问题）
    m_stack->setCurrentIndex(0);
    m_topBar->setPageTitle(QStringLiteral(""));
    m_topBar->setUserAreaVisible(false);
    updateSidebarActive(QStringLiteral("login"));
    // 注销后抑制自动刷脸登录：人未离开摄像头画面时不立即自动回登，
    // 离开画面后恢复（onFaceLost清除），保证注销后稳定停在刷脸页面
    m_loginPage->suppressAutoLoginAfterLogout();
    // 摄像头识别恢复：注销已停掉摄像头，切回登录页时重新启动（否则需重启程序才能刷脸）
    m_loginPage->resumeFaceRecognition();
    emit userLoggedOut();
}

/**
 * @brief 按页面注册名切换当前页面
 * @param name 页面注册名；传了没注册的名字时不做切换
 */
void MainWindow::navigateToPage(const QString& name) {
    showPage(name);
}

// 定时检查是否到了数据库备份时间
// 每小时检查一次，根据备份周期（每日/每周一/每周日）判断是否需要备份
// 同一天只备份一次（通过 m_lastBackupDate 去重）
void MainWindow::onBackupCheckTimeout() {
    auto& cfg = AppConfig::instance();
    if (!cfg.backupAutoEnabled()) return;  // 自动备份未启用

    QDate today = QDate::currentDate();
    // 同一天不重复备份
    if (m_lastBackupDate == today) return;

    int period = cfg.backupPeriod();
    int dayOfWeek = today.dayOfWeek();  // 1=周一, 7=周日
    bool shouldBackup = false;
    if (period == 0) {
        shouldBackup = true;  // 每日
    } else if (period == 1) {
        shouldBackup = (dayOfWeek == 1);  // 每周一
    } else if (period == 2) {
        shouldBackup = (dayOfWeek == 7);  // 每周日
    }

    if (!shouldBackup) return;

    // 到了备份时间，执行数据库备份
    // 备份逻辑复用 SystemSettingsPage::performDatabaseBackup 的核心代码
    QString backupPath = cfg.backupPath();
    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");

    // 确保备份目录存在
    QDir dir;
    if (!dir.exists(backupPath)) {
        if (!dir.mkpath(backupPath)) {
            qWarning() << "[BackupCheck] Cannot create backup dir:" << backupPath;
            return;
        }
    }

    // 磁盘容量保护：可用比例不足时先静默清理最旧的备份文件，用户无感知
    DiskGuard::ensureFreePercent(backupPath, { QStringLiteral("smartcabinet_backup_*.sql") });

    // 数据库连接统一由 MySQL 提供，备份统一走 mysqldump 导出。
    QString backupFile = backupPath + QDir::separator() +
                         QStringLiteral("smartcabinet_backup_%1.sql").arg(timestamp);
    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, today, backupFile](int exitCode, QProcess::ExitStatus) {
        auto* p = qobject_cast<QProcess*>(sender());
        if (!p) return;
        p->deleteLater();
        if (exitCode == 0) {
            m_lastBackupDate = today;
            qInfo() << "[BackupCheck] MySQL auto backup success:" << backupFile;
        } else {
            qWarning() << "[BackupCheck] MySQL auto backup failed, exitCode:" << exitCode;
        }
    });
    proc->setStandardOutputFile(backupFile);
    proc->start("mysqldump", QStringList()
                << QStringLiteral("-h%1").arg(cfg.dbHost())
                << QStringLiteral("-u%1").arg(cfg.dbUser())
                << QStringLiteral("-p%1").arg(cfg.dbPass())
                << cfg.dbName());
    if (!proc->waitForStarted(3000)) {
        qWarning() << "[BackupCheck] Cannot start mysqldump";
        proc->deleteLater();
    }
}


