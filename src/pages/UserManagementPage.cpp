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
#include "components/TableHeaderFilter.h"  // 表头姓名/角色筛选按钮
#include "components/FilterHeaderView.h"   // 自绘筛选三角的表头视图
#include "utils/StyleHelper.h"
#include "controller/UserController.h"
#include "services/AuthService.h"
#include "services/SettingService.h"
#include "services/FaceRecognitionService.h"  // 人脸录入/清除
#include "components/BaseDialog.h"  // 统一圆角对话框基类
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QSet>
#include <QSignalBlocker>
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
    // 初始化安全软键盘 - 确认键只收起键盘
    m_softKeyboard = new SoftKeyboard(this);
    connect(m_softKeyboard, &SoftKeyboard::confirmed, this, [this]() {
        m_softKeyboard->hide();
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
    // 桥接.ui控件
    m_addBtn = ui->addBtn;
    m_table = ui->table;
    // 用自绘筛选三角的自定义表头替换默认表头，后续列宽/高度设置作用于新表头
    m_filterHeader = new FilterHeaderView(m_table);
    m_table->setHorizontalHeader(m_filterHeader);
    m_paginationBar = ui->paginationBar;

    // 新增用户
    connect(m_addBtn, &QPushButton::clicked, this, &UserManagementPage::onAddUser);

    // 分页
    connect(m_paginationBar, &PaginationBar::prevClicked, this, &UserManagementPage::onPrevPage);
    connect(m_paginationBar, &PaginationBar::nextClicked, this, &UserManagementPage::onNextPage);

    // 表格列宽策略：数据列Stretch均分，操作列Fixed 280px（编辑/删除 触屏按钮）
    // 列布局：姓名/角色/操作（共3列）
    m_table->horizontalHeader()->setStretchLastSection(false);
    for (int i = 0; i < 2; i++) {
        m_table->horizontalHeader()->setSectionResizeMode(i, QHeaderView::Stretch);
    }
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Fixed);
    m_table->setColumnWidth(2, 280);
    m_table->horizontalHeader()->setMinimumSectionSize(60);
    m_table->horizontalHeader()->setFixedHeight(48);  // 表头固定48px，为自绘筛选箭头预留空间

    // 表头筛选：姓名多选、角色单选
    setupHeaderFilters();
    refreshNameFilterOptions();
}

/**
 * @brief 刷新页面数据与统计显示
 */
void UserManagementPage::refresh() {
    refreshNameFilterOptions();
    loadUsers();
}


// ==============================================================
// 【② 查询与筛选（表头姓名/角色筛选）
// ==============================================================
/**
 * @brief 加载用户
 */
void UserManagementPage::loadUsers() {
    // 通过UserController替代直接调用db/UserDAO
    UserController ctrl;
    QList<User> users;    // 当前页要显示的用户
    QList<User> matched;  // 姓名多选时合并后的全量匹配
    int total = 0;

    if (m_selectedNames.isEmpty()) {
        // 未勾选姓名：服务端分页查询（用户管理列表不展示内置维护账号）
        auto pageResult = ctrl.getUserList(m_currentPage, m_pageSize,
                                           QString(), QString(), m_roleFilterValue, true);
        users = pageResult.list;
        total = pageResult.total;
    } else {
        // 姓名多选：逐个姓名取全量结果，按用户编号去重合并后本地分页
        // 后端 getUserList 仅支持单个 keyword 模糊匹配，故循环合并
        QSet<int> seenIds;
        for (const QString& name : m_selectedNames) {
            auto nameResult = ctrl.getUserList(1, SC::PAGE_SIZE_UNLIMITED,
                                               name, QString(), m_roleFilterValue, true);
            for (const User& u : nameResult.list) {
                if (seenIds.contains(u.userId)) continue;
                seenIds.insert(u.userId);
                matched.append(u);
            }
        }
        total = matched.size();
        int start = (m_currentPage - 1) * m_pageSize;
        for (int i = start; i < start + m_pageSize && i < matched.size(); ++i) {
            users.append(matched.at(i));
        }
    }
    m_totalRecords = total;

    // 更新分页信息
    int totalPages = (m_totalRecords + m_pageSize - 1) / m_pageSize;
    m_paginationBar->setPageInfo(m_currentPage, totalPages);
    m_paginationBar->setTotalRecords(m_totalRecords);

    // 填充表格（列：姓名/角色/操作）
    m_table->setRowCount(users.size());
    for (int i = 0; i < users.size(); ++i) {
        const User& u = users.at(i);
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

        // "删除"按钮 (64x36)：有未归还工具时置灰不可点，悬停提示原因
        auto* deleteLink = new QPushButton(QStringLiteral("删除"));
        deleteLink->setFixedSize(64, 36);
        deleteLink->setStyleSheet(
            "QPushButton{background:#8b0000;color:#fff;border:none;border-radius:8px;"
            "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
            "QPushButton:hover{background:#a51515;}"
            "QPushButton:pressed{background:#6b0000;}"
            "QPushButton:disabled{background:#d9d9d9;color:#bfbfbf;}"
        );
        deleteLink->setCursor(Qt::PointingHandCursor);
        // 删除入口以 Controller 校验为准，此处仅前置提示
        // 内置维护账号可删除任意用户；其他管理员只能删除普通用户
        QString disableReason;
        if (u.role == SC::ROLE_ADMIN && m_currentUsername != SC::HIDDEN_ADMIN_USERNAME) {
            disableReason = QStringLiteral("管理员只能删除普通用户，删除管理员请使用内置维护账号");
        } else if (ctrl.hasActiveBorrows(userId)) {
            disableReason = QStringLiteral("该用户有未归还工具，请先完成归还后再删除");
        }
        if (!disableReason.isEmpty()) {
            deleteLink->setEnabled(false);
            deleteLink->setAttribute(Qt::WA_AlwaysShowToolTips, true);
            deleteLink->setToolTip(disableReason);
        }
        connect(deleteLink, &QPushButton::clicked, this, [this, userId, i] { m_table->selectRow(i); onDeleteUser(userId); });

        opLayout->addWidget(editLink);
        opLayout->addWidget(deleteLink);
        opLayout->addStretch();
        m_table->setCellWidget(i, 2, opWidget);
        m_table->setRowHeight(i, 64);  // 64 行高加大，确保36px按钮+8px边距完整显示不裁剪
    }
}


/**
 * @brief 注册姓名/角色筛选控制器到自绘表头，控制器隐藏后仅作为弹窗入口
 */
void UserManagementPage::setupHeaderFilters() {
    m_nameHeaderFilter = new TableHeaderFilter(QStringLiteral("姓名"), m_table);
    m_nameHeaderFilter->setObjectName(QStringLiteral("nameHeaderFilter"));
    connect(m_nameHeaderFilter, &TableHeaderFilter::selectionChanged,
            this, &UserManagementPage::onNameFilterChanged);

    m_roleHeaderFilter = new TableHeaderFilter(QStringLiteral("角色"), m_table, true);
    m_roleHeaderFilter->setObjectName(QStringLiteral("roleHeaderFilter"));
    m_roleHeaderFilter->setOptions({QStringLiteral("管理员"), QStringLiteral("普通用户")});
    connect(m_roleHeaderFilter, &TableHeaderFilter::selectionChanged,
            this, &UserManagementPage::onRoleFilterChanged);

    // 注册到自绘表头：由表头绘制三角并弹出筛选，控制器自身隐藏
    m_filterHeader->setFilterColumn(0, m_nameHeaderFilter);
    m_filterHeader->setFilterColumn(1, m_roleHeaderFilter);
    m_nameHeaderFilter->hide();
    m_roleHeaderFilter->hide();
}

/**
 * @brief 收集全部未注销用户姓名，刷新选项并裁剪已失效的已选姓名
 */
void UserManagementPage::refreshNameFilterOptions() {
    UserController ctrl;
    auto allResult = ctrl.getUserList(1, SC::PAGE_SIZE_UNLIMITED,
                                      QString(), QString(), QString(), true);
    QStringList names;
    for (const User& u : allResult.list) {
        if (u.realName.isEmpty() || names.contains(u.realName)) continue;
        names.append(u.realName);
    }
    names.sort(Qt::CaseInsensitive);
    // 删除用户后其姓名不再出现在候选列表中，裁剪已选集合避免筛选结果为空
    QSet<QString> availableNames;
    for (const QString& name : names) availableNames.insert(name);
    QStringList retained;
    for (const QString& name : m_selectedNames) {
        if (availableNames.contains(name)) retained.append(name);
    }
    m_selectedNames = retained;
    if (m_nameHeaderFilter) {
        QSignalBlocker blocker(m_nameHeaderFilter);
        m_nameHeaderFilter->setOptions(names);
        m_nameHeaderFilter->setSelected(m_selectedNames);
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
 * @brief 接收主窗口登录用户信息，记录当前用户编号与账号（删除自身与管理员的判断依据）
 * @param user 登录用户信息，含 userId 与 username
 * @return 无
 */
void UserManagementPage::onUserLoggedIn(const QJsonObject& user) {
    m_currentUserId = user["userId"].toInt();
    m_currentUsername = user["username"].toString();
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

    // 槽层二次校验：绕过置灰按钮直接调用时同样拦截
    if (user.username == SC::HIDDEN_ADMIN_USERNAME) {
        MessageDialog::showWarning(this, QStringLiteral("无法删除"),
                                   QStringLiteral("内置维护账号不可删除"));
        return;
    }
    if (user.role == SC::ROLE_ADMIN && m_currentUsername != SC::HIDDEN_ADMIN_USERNAME) {
        MessageDialog::showWarning(this, QStringLiteral("无法删除"),
                                   QStringLiteral("管理员只能删除普通用户，删除管理员请使用内置维护账号"));
        return;
    }

    if (!MessageDialog::showQuestion(this, QStringLiteral("确认删除"),
        QStringLiteral("确定要删除用户「%1」吗？删除后该用户将无法登录。").arg(user.realName))) return;

    QString reason;
    if (!ctrl.deleteUser(userId, &reason)) {
        MessageDialog::showWarning(this, QStringLiteral("无法删除"), reason);
        return;
    }

    MessageDialog::showSuccess(this, QStringLiteral("操作成功"),
                               QStringLiteral("用户「%1」已删除").arg(user.realName));
    refreshNameFilterOptions();
    loadUsers();
}

// ==============================================================
// 【④ 用户增删改（新增/编辑/删除/提交）
//   表单校验、口令设置、姓名查重
// 【⑤ 输入控件事件
//   软键盘弹起
// ==============================================================
/**
 * @brief 事件过滤器：拦截控件与窗口事件并转交专用处理
 * @param obj 被监视的对象
 * @param event 事件对象，由 Qt 事件系统传入
 * @return 操作是否成功（true=成功，false=失败）
 */
bool UserManagementPage::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress) {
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

/**
 * @brief 姓名表头筛选变化：保存勾选姓名并从第1页重新加载
 * @param selected 勾选的姓名集合，空=不过滤
 * @return 无
 */
void UserManagementPage::onNameFilterChanged(const QStringList& selected) {
    m_selectedNames = selected;
    m_currentPage = 1;
    loadUsers();
}

/**
 * @brief 角色表头筛选变化：映射显示值为库值并重新加载
 * @param selected 勾选的角色（单选），空=不过滤
 * @return 无
 */
void UserManagementPage::onRoleFilterChanged(const QStringList& selected) {
    m_roleFilterValue.clear();
    if (!selected.isEmpty()) {
        m_roleFilterValue = (selected.first() == QStringLiteral("管理员"))
                          ? SC::ROLE_ADMIN : SC::ROLE_USER;
    }
    m_currentPage = 1;
    loadUsers();
}
