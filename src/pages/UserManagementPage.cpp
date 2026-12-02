/**
 * @file UserManagementPage.cpp
 * @brief 人员管理页面实现 - 1:1复刻BS端UserManagement.vue
 * @author 袁燕
 */
#include "UserManagementPage.h"
#include "MainWindow.h"  // 登录成功信号：获取当前登录用户ID
#include "ui_UserManagementPage.h"
#include <QTableWidget>  // 用户列表表格
#include "components/PaginationBar.h"
#include "components/SoftKeyboard.h"
#include "components/NumKeypad.h"
#include "components/SingleSelectFilter.h"  // 通用单选筛选组件
#include "utils/StyleHelper.h"
#include "controller/UserController.h"
#include "services/AuthService.h"
#include "services/SettingService.h"
#include "services/FaceRecognitionService.h"  // 人脸录入/清除
#include "components/BaseDialog.h"  // 统一圆角对话框基类
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QDialog>
#include "components/MessageDialog.h"
#include <QDebug>
#include <QPushButton>
#include <QTimer>  // 人脸录入成功延迟关闭
#include <functional>  // std::function
#include "common/Constants.h"
#include <QFrame>

/**
 * @brief 构造函数，初始化 UserManagementPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
UserManagementPage::UserManagementPage(QWidget* parent) : QWidget(parent), ui(new Ui::UserManagementPage),
    m_userDialog(nullptr), m_editUserId(0), m_currentPage(1), m_pageSize(20), m_totalRecords(0) {
    // 静态布局来自UserManagementPage.ui（Qt Designer可视化维护）
    ui->setupUi(this);
    setupUI();
    // 初始化安全软键盘 - attach已负责输入，确认键按用途决定是否立即查询
    m_softKeyboard = new SoftKeyboard(this);
    connect(m_softKeyboard, &SoftKeyboard::confirmed, this, [this]() {
        m_softKeyboard->hide();
        if (m_keyboardForSearch) onSearch();  // 搜索框键盘：点"搜索"直接出结果
    });
    connect(m_softKeyboard, &SoftKeyboard::cancelled, this, [this]() {
        m_softKeyboard->hide();
    });
    // 主窗口登录成功后发出用户信息，页面据此禁止删除当前登录用户
    QTimer::singleShot(0, this, [this]() {
        MainWindow* mainWindow = qobject_cast<MainWindow*>(window());
        if (mainWindow) {
            connect(mainWindow, &MainWindow::userLoggedIn,
                    this, &UserManagementPage::onUserLoggedIn);
        }
    });
}

UserManagementPage::~UserManagementPage() {
    delete ui;
}


// ==============================================================
// 【① 界面构建与用户列表加载
//   工具栏、角色筛选、用户表格与分页
// ==============================================================
/**
 * @brief 构建页面界面：读取 .ui 静态布局并补充动态控件
 */
void UserManagementPage::setupUI() {
    // 桥接.ui控件（业务逻辑沿用m_成员，零改动）
    m_addBtn = ui->addBtn;
    m_searchEdit = ui->searchBar->lineEdit();
    m_searchEdit->setPlaceholderText(QStringLiteral("搜索姓名..."));
    m_searchEdit->setReadOnly(true);
    m_searchEdit->setCursor(Qt::PointingHandCursor);
    m_searchKeyboardBtn = ui->searchBar->keyboardButton();
    m_searchBtn = ui->searchBtn;
    m_resetBtn = ui->resetBtn;
    m_table = ui->table;
    m_paginationBar = ui->paginationBar;

    // 搜索框行为（点击弹软键盘）
    m_searchEdit->setCursor(Qt::PointingHandCursor);
    m_searchEdit->installEventFilter(this);
    connect(m_searchKeyboardBtn, &QPushButton::clicked, this, &UserManagementPage::onSearchFieldClicked);

    // 新增用户
    connect(m_addBtn, &QPushButton::clicked, this, &UserManagementPage::onAddUser);

    // 角色筛选 - CheckBox样式单选组件（自定义组件装入.ui槽位）
    m_roleFilter = new SingleSelectFilter(QStringLiteral("全部角色"), this);
    m_roleFilter->setOptions({QStringLiteral("全部角色"), QStringLiteral("管理员"),
                              QStringLiteral("普通用户")});
    connect(m_roleFilter, &SingleSelectFilter::selectionChanged, this, [this](const QString&) { m_currentPage = 1; loadUsers(); });
    ui->roleFilterSlotLayout->addWidget(m_roleFilter);

    // 查询/重置/分页
    connect(m_searchBtn, &QPushButton::clicked, this, &UserManagementPage::onSearch);
    connect(m_resetBtn, &QPushButton::clicked, this, &UserManagementPage::onReset);
    connect(m_paginationBar, &PaginationBar::prevClicked, this, &UserManagementPage::onPrevPage);
    connect(m_paginationBar, &PaginationBar::nextClicked, this, &UserManagementPage::onNextPage);

    // 表格列宽策略：数据列Stretch均分，操作列Fixed 280px（编辑/禁用·启用/删除 触屏按钮）
    // 列布局：姓名/角色/操作（共3列）
    m_table->horizontalHeader()->setStretchLastSection(false);
    for (int i = 0; i < 2; i++) {
        m_table->horizontalHeader()->setSectionResizeMode(i, QHeaderView::Stretch);
    }
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_table->setColumnWidth(2, 280);
    m_table->horizontalHeader()->setMinimumSectionSize(60);
}

/**
 * @brief 刷新页面数据与统计显示
 */
void UserManagementPage::refresh() {
    loadUsers();
}


// ==============================================================
// 【② 查询与筛选（搜索/重置/角色筛选）
//   搜索条件与角色筛选交互
// ==============================================================
/**
 * @brief 处理搜索
 */
void UserManagementPage::onSearch() {
    m_currentPage = 1;  // 筛选查询必须重置到第1页
    loadUsers();
}

/**
 * @brief 处理重置
 */
void UserManagementPage::onReset() {
    // 重置所有筛选条件
    m_searchEdit->clear();
    m_roleFilter->reset();  // SingleSelectFilter::reset()
    m_currentPage = 1;  // 重置筛选必须重置到第1页
    loadUsers();
}

/**
 * @brief 加载用户
 */
void UserManagementPage::loadUsers() {
    QString kw = m_searchEdit->text().trimmed();
    QString roleText = m_roleFilter->selectedText();
    int roleIdx = m_roleFilter->selectedIndex();
    // 角色筛选：显示值→库值映射
    QString role;
    if (roleIdx > 0) {
        role = (roleText == QStringLiteral("管理员")) ? SC::ROLE_ADMIN : SC::ROLE_USER;
    }

  // 通过UserController替代直接调用db/UserDAO
    UserController ctrl;
    auto pageResult = ctrl.getUserList(m_currentPage, m_pageSize, kw, QString(), role);
    m_totalRecords = pageResult.total;

    // 更新分页信息
    int totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    m_paginationBar->setPageInfo(m_currentPage, totalPages);
    m_paginationBar->setTotalRecords(m_totalRecords);

    // 填充表格（列：姓名/角色/操作）
    m_table->setRowCount(pageResult.list.size());
    for (int i = 0; i < pageResult.list.size(); ++i) {
        const User& u = pageResult.list[i];
        int userId = u.userId;
        // 两种角色显示：管理员 / 普通用户
        QString roleText = (u.role == SC::ROLE_ADMIN)
            ? QStringLiteral("管理员") : QStringLiteral("普通用户");
        m_table->setItem(i, 0, new QTableWidgetItem(u.realName));  // 姓名

        // 角色标签仿照设计图：小圆角标签样式
        auto* roleItem = new QTableWidgetItem(roleText);
        roleItem->setTextAlignment(Qt::AlignCenter);
        if (u.role == SC::ROLE_ADMIN) {
            roleItem->setForeground(QColor("#2b6cdf"));
            roleItem->setBackground(QColor("#e6f0ff"));
        } else {
            roleItem->setForeground(QColor("#389e0d"));
            roleItem->setBackground(QColor("#f0f9e8"));
        }
        QFont roleFont = roleItem->font();
        roleFont.setBold(true);
        roleItem->setFont(roleFont);
        m_table->setItem(i, 1, roleItem);

        // 按钮加大+间距增大，确保触屏可点、文字完整显示
        auto* opWidget = new QWidget();
        opWidget->setStyleSheet("background:transparent;");
        auto* opLayout = new QHBoxLayout(opWidget);
        opLayout->setContentsMargins(4, 4, 4, 4);
        opLayout->setSpacing(8);  // 8 按钮间距加大

        // "编辑"按钮 (64x36, 触屏优化)
        auto* editLink = new QPushButton(QStringLiteral("编辑"));
        editLink->setFixedSize(64, 36);
        editLink->setStyleSheet(
            "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:8px;"
            "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
            "QPushButton:hover{background:#3d8ae0;}"
            "QPushButton:pressed{background:#2b6cdf;}"
        );
        editLink->setCursor(Qt::PointingHandCursor);
        connect(editLink, &QPushButton::clicked, this, [this, userId, i] { m_table->selectRow(i); onEditUser(userId); });

        // "禁用/启用"按钮 (64x36)
        bool isActive = (u.status == SC::USER_ACTIVE);
        auto* toggleLink = new QPushButton(isActive ? QStringLiteral("禁用") : QStringLiteral("启用"));
        toggleLink->setFixedSize(64, 36);
        QString toggleBg = isActive ? "#e74c3c" : "#27ae60";
        QString toggleHoverBg = isActive ? "#c0392b" : "#219a52";
        toggleLink->setStyleSheet(QString(
            "QPushButton{background:%1;color:#fff;border:none;border-radius:8px;"
            "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
            "QPushButton:hover{background:%2;}"
            "QPushButton:pressed{background:%3;}"
        ).arg(toggleBg, toggleHoverBg, isActive ? "#a93226" : "#1e8449"));
        toggleLink->setCursor(Qt::PointingHandCursor);
        connect(toggleLink, &QPushButton::clicked, this, [this, userId, i] { m_table->selectRow(i); onToggleUserStatus(userId); });

        // "删除"按钮 (64x36)：软删除用户，有未归还工具时由 Controller 拒绝并提示原因
        auto* deleteLink = new QPushButton(QStringLiteral("删除"));
        deleteLink->setFixedSize(64, 36);
        deleteLink->setStyleSheet(
            "QPushButton{background:#8b0000;color:#fff;border:none;border-radius:8px;"
            "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
            "QPushButton:hover{background:#a51515;}"
            "QPushButton:pressed{background:#6b0000;}"
        );
        deleteLink->setCursor(Qt::PointingHandCursor);
        connect(deleteLink, &QPushButton::clicked, this, [this, userId, i] { m_table->selectRow(i); onDeleteUser(userId); });

        opLayout->addWidget(editLink);
        opLayout->addWidget(toggleLink);
        opLayout->addWidget(deleteLink);
        opLayout->addStretch();
        m_table->setCellWidget(i, 2, opWidget);
        m_table->setRowHeight(i, 64);  // 64 行高加大，确保36px按钮+8px边距完整显示不裁剪
    }
}


// ==============================================================
// 【③ 分页
//   上一页/下一页
// ==============================================================
/**
 * @brief 处理页面
 */
void UserManagementPage::onPrevPage() {
    if (m_currentPage > 1) {
        m_currentPage--;
        loadUsers();
    }
}

/**
 * @brief 处理页面
 */
void UserManagementPage::onNextPage() {
    int totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    if (m_currentPage < totalPages) {
        m_currentPage++;
        loadUsers();
    }
}


/**
 * @brief 接收主窗口登录用户信息，记录当前登录用户ID（列表禁止删除自身）
 * @param user 登录用户信息，userId 为当前登录用户编号
 * @return 无
 */
void UserManagementPage::onUserLoggedIn(const QJsonObject& user) {
    m_currentUserId = user["userId"].toInt();
}

/**
 * @brief 删除用户槽：确认后走软删除，无未归还工具才允许删除
 * @param userId 待删除用户编号
 * @return 无
 */
void UserManagementPage::onDeleteUser(int userId) {
    // 禁止删除当前登录用户
    if (userId == m_currentUserId) {
        MessageDialog::showWarning(this, QStringLiteral("无法删除"),
                                   QStringLiteral("不能删除当前登录的用户"));
        return;
    }

    UserController ctrl;
    User user = ctrl.getUserById(userId);
    if (user.userId == 0) return;

    if (!MessageDialog::showQuestion(this, QStringLiteral("确认删除"),
        QStringLiteral("确定要删除用户「%1」吗？删除后该用户将无法登录。").arg(user.realName))) return;

    QString reason;
    if (!ctrl.deleteUser(userId, &reason)) {
        MessageDialog::showWarning(this, QStringLiteral("无法删除"), reason);
        return;
    }

    MessageDialog::showSuccess(this, QStringLiteral("操作成功"),
                               QStringLiteral("用户「%1」已删除").arg(user.realName));
    loadUsers();
}

// ==============================================================
// 【④ 用户增删改（新增/编辑/删除/提交）
//   表单校验、口令设置、姓名查重
// 【⑤ 输入控件事件
//   软键盘弹起
// ==============================================================
/**
 * @brief 处理搜索输入框点击事件
 */
void UserManagementPage::onSearchFieldClicked() {
    // 先隐藏数字键盘防止穿透残留
    if (m_numKeypad) m_numKeypad->hide();
    if (m_softKeyboard && m_searchEdit) {
        m_keyboardForSearch = true;                          // 确认键=立即查询
        m_softKeyboard->setMode(SoftKeyboard::ModeCn);       // 搜索姓名以中文为主，默认拼音输入
        m_softKeyboard->setSurnameMode(false);
        m_softKeyboard->setConfirmText(QStringLiteral("搜索"));
        m_softKeyboard->attach(m_searchEdit);
        m_softKeyboard->show();
    }
}

/**
 * @brief 事件过滤器：拦截控件与窗口事件并转交专用处理
 * @param obj 被监视的对象
 * @param event 事件对象，由 Qt 事件系统传入
 * @return 操作是否成功（true=成功，false=失败）
 */
bool UserManagementPage::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress) {
        if (obj == m_searchEdit) {
            onSearchFieldClicked();
            return true;
        }
        // 姓名：点击弹出中文软键盘（内置拼音词库）
        if (obj == m_dlgRealName) {
            if (!m_dlgRealName->isEnabled()) {
                return QWidget::eventFilter(obj, event);
            }
            if (m_numKeypad) m_numKeypad->hide();
            if (m_softKeyboard) {
                m_keyboardForSearch = false;  // 姓名字段：确认键只关闭键盘
                m_softKeyboard->setMode(SoftKeyboard::ModeCn);
                m_softKeyboard->setSurnameMode(true);
                m_softKeyboard->setConfirmText(QStringLiteral("完成"));
                m_softKeyboard->attach(m_dlgRealName);
                m_softKeyboard->show();
            }
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}

/**
 * @brief 禁用/启用用户：状态互斥与二次确认
 * @param userId 用户唯一标识 user_id
 */
void UserManagementPage::onToggleUserStatus(int userId) {
  // 通过UserController替代直接调用db/UserDAO
    UserController ctrl;
    User user = ctrl.getUserById(userId);
    if (user.userId == 0) return;

    QString currentStatus = user.status;
    QString newStatus = (currentStatus == SC::USER_ACTIVE) ? SC::USER_DISABLED : SC::USER_ACTIVE;
    QString actionText = (newStatus == SC::USER_DISABLED) ? "禁用" : "启用";

    if (!MessageDialog::showQuestion(this, QStringLiteral("确认操作"),
        QStringLiteral("确定要%1用户「%2」吗？").arg(actionText).arg(user.realName))) return;

    // 调用UserController的setUserStatus
    bool ok = ctrl.setUserStatus(userId, newStatus);

    if (ok) {
        // 标题已表达"成功"，正文给出具体对象与动作，避免两处控件说同一句话
        MessageDialog::showSuccess(this, QStringLiteral("操作成功"),
                                   QStringLiteral("%1 已%2").arg(user.realName, actionText));
        loadUsers();
    } else {
        MessageDialog::showError(this, QStringLiteral("提示"),
                                 QStringLiteral("操作失败，请重试"));
    }
}

// 人脸录入相关定义（FaceEnrollCtx 会话结构、5方位检测常量 POSTURE_*）见
// UserManagementPageFaceEnroll.cpp（定义与使用它的方法同文件）

// ==============================================================

/**
 * @brief 角色按钮组样式更新 — 44px高统一弹窗内按钮风格
 */
void UserManagementPage::updateRoleBtnStyles() {
    QPushButton* btns[2] = { m_dlgRoleBtn1, m_dlgRoleBtn2 };
    for (int i = 0; i < 2; ++i) {
        if (!btns[i]) continue;
        bool sel = (i == m_dlgRoleMode);
        btns[i]->setChecked(sel);
        if (sel) {
            btns[i]->setStyleSheet(StyleHelper::buttonGroupPrimary());
        } else {
            btns[i]->setStyleSheet(StyleHelper::buttonGroupDefault());
        }
    }
}
