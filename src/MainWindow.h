/**
 * @file MainWindow.h
 * @brief 主窗口 - TopBar(68px) + 左侧264px深蓝侧边栏 + QStackedWidget
 * @author 袁燕
 */
#pragma once
#include <QMainWindow>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QPushButton>
#include <QJsonObject>
#include <QList>
#include <QTimer>
#include <QDateTime>
#include <QEvent>
#include "common/IdleTimeoutGuard.h"

class TopBar;
class QDialog;
class LoginPage;
class MenuHomePage;
class UserManagementPage;
class ToolBorrowPage;
class ToolReturnPage;
class ToolCheckinPage;
class LedgerStatsPage;
class SystemSettingsPage;
class EdgeService;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow();
    void showPage(const QString& name);
    void setCurrentUser(const QJsonObject& user);
    /// 注入边缘机通信服务（main.cpp 创建后调用；识别结果经本类适配转发给出入库页，
    /// 页面不直接持有通信层，符合分层铁律）
    void setEdgeService(EdgeService* svc);
    /// 全局事件过滤：鼠标/键盘/触摸操作重置空闲计时
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void userLoggedIn(QJsonObject user);
    void userLoggedOut();

private slots:
    void onLoginSuccess(const QJsonObject& user);
    void onLogout();
    void navigateToPage(const QString& name);
    /// 功能导航主页卡片点击分流：动作标识弹会话/对话框，页面名统一跳转
    void onMenuCardClicked(const QString& key);
    void onBackupCheckTimeout();  // 定时检查是否到了备份时间
    void onIdleTimeoutCheck();    // 检查是否达到无操作自动退出阈值
    void onOverdueScanTimeout();  ///< 定时扫描到期未还记录并写入逾期告警

private:
    void setupUI();
    void setupTopBar();
    QWidget* createSidebar();
    void updateSidebarActive(const QString& name);
    void updateSidebarVisibility();
    /// 进入功能导航主页：按当前登录角色注入卡片
    void enterMenuHomePage();
    /// 按当前登录角色刷新导航主页卡片与欢迎语
    void refreshMenuCards();
    /// 启动开柜借用/归还会话（两种角色共用，会话结束回导航主页）
    void startCabinetSession();
    /// 弹出业务复核明细对话框（"明细查询"卡片）
    void showOperationReview();
    /// 工具清点：不开柜门，开灯→请求识别→识别成功后重查库刷新顶栏统计（只读，不写库）
    void startQuickCount();
    /// 弹出工具详情对话框（全量工具清单，状态/机组表头筛选）
    void showToolDetail();
    /// 全屏打开维护弹窗（TopBar"维护"按钮触发）
    void showMaintenanceDialog();
    /// 给全屏对话框挂管理员同款顶栏（复用TopBar组件，普通用户子界面头部统一）
    /// @param dlg 目标全屏对话框（须已有QVBoxLayout主布局，顶栏插入第0行）
    /// @param title 顶栏页面标题
    /// @return 创建的TopBar指针
    /// @note 信号语义与主窗口一致：主页=关闭对话框回功能主页；
    ///       注销=关闭对话框后注销回登录页；维护=全屏打开维护弹窗
    TopBar* attachDialogTopBar(QDialog* dlg, const QString& title);
    /// 工具统计文本（总数/已借出/在库，按本机机组）：主页面与子页面共用同一口径
    static QString toolStatsText();

    // 布局组件
    TopBar* m_topBar;
    QStackedWidget* m_stack;
    QWidget* m_sidebar;
    QWidget* m_contentArea;  // sidebar + stack 的容器
    QWidget* m_userFlowCover = nullptr;  // 普通用户流程遮罩页（防弹窗间隙闪现登录页）

    QVBoxLayout* m_sidebarNav;
    QList<QPushButton*> m_navButtons;

    QJsonObject m_user;
    /// 登录过渡流程进行中（强制改密弹窗期间）：防loginSuccess重入导致弹窗叠加
    bool m_loginFlowBusy = false;

    // 7个常驻页面（人脸录入功能集成在人员管理页；告警与设置已迁入维护弹窗）
    LoginPage* m_loginPage;
    MenuHomePage* m_menuHomePage = nullptr;  // 功能导航主页（登录后大按钮入口页）
    UserManagementPage* m_userMgmtPage;
    ToolBorrowPage* m_borrowPage;
    ToolReturnPage* m_returnPage;
    ToolCheckinPage* m_checkinPage;
    LedgerStatsPage* m_ledgerPage;

    // 与边缘计算机通信接口（main.cpp 创建并注入，识别结果适配后转给出入库页）
    EdgeService* m_edgeService = nullptr;

    // 数据库备份检查定时器（每小时检查一次是否到了备份时间）
    QTimer* m_backupCheckTimer = nullptr;
    QDate m_lastBackupDate;          // 上次备份日期（避免同一天重复备份）

    // 无操作自动退出：登录期间每秒检查一次空闲时长
    QTimer* m_idleTimer = nullptr;
    common::IdleTimeoutGuard m_idleGuard;
    int m_idleTimeoutMs = 0;  // 当前生效的空闲阈值，配置变化时同步刷新判定器

    // 到期未还扫描定时器（每小时扫描一次，启动时立即扫描）
    QTimer* m_overdueScanTimer = nullptr;
};
