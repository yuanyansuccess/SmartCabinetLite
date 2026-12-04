/**
 * @file UserManagementPage.h
 * @brief 人员管理页面（1:1复刻BS端UserManagement.vue）
 * @author 袁燕
 */
#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QLineEdit>
#include <QPushButton>
#include <QStringList>
class QTableWidget;  // 前置声明：仅指针使用，降低编译耦合
#include <QLabel>
#include <QDialog>
#include <QFrame>

class SoftKeyboard;
class NumKeypad;
class TableHeaderFilter;  // 表头筛选按钮（姓名多选/角色单选）
class FilterHeaderView;  // 自绘筛选三角的表头视图
class BaseDialog;  // 统一圆角对话框基类
class QVBoxLayout;
class QNetworkReply;
struct User;  // 用户数据模型
struct FaceEnrollCtx;  // 人脸录入会话上下文（定义于UserManagementPage.cpp）

class PaginationBar;  // 通用分页栏组件

namespace Ui { class UserManagementPage; }  // Qt Designer 生成的静态布局

class UserManagementPage : public QWidget {
    Q_OBJECT
public:
    explicit UserManagementPage(QWidget* parent = nullptr);
    ~UserManagementPage();
    void refresh();

protected:
    bool eventFilter(QObject* obj, QEvent* event) override;  // 弹窗输入控件软键盘事件

private slots:
    void onAddUser();
    void onEditUser(int userId);
    void onSubmitUser();
    void onPrevPage();
    void onNextPage();
    void onDeleteUser(int userId);  // 删除用户（软删除）
    /** 接收主窗口登录用户信息，记录当前登录用户ID */
    void onUserLoggedIn(const QJsonObject& user);
    /** 编辑对话框内一键重置口令为初始密码 */
    void onResetPwdInDialog();
    /** 编辑对话框内人脸录入/查看：未录入打开采集流程，已录入打开查看与清除 */
    void onFaceEnrollInDialog();
    /** 姓名表头筛选变化：按勾选姓名集合过滤列表 */
    void onNameFilterChanged(const QStringList& selected);
    /** 角色表头筛选变化：单选管理员/普通用户，空=不过滤 */
    void onRoleFilterChanged(const QStringList& selected);
    // 更新角色按钮组样式
    void updateRoleBtnStyles();
  // 初始化用户对话框（仅创建控件，不弹窗），供onAddUser/onEditUser复用
    void createUserDialog();
    /** 人脸录入相关 */
    void onFaceEnroll(int userId);
    void onFaceEnrolledClick(int userId, const QString& realName);

private:
    void setupUI();
    void loadUsers();
    /** 创建姓名/角色筛选控制器并注册到自绘表头 */
    void setupHeaderFilters();
    /** 收集全部用户姓名，刷新姓名筛选选项 */
    void refreshNameFilterOptions();

    /** 人脸录入对话框构建与状态机（ctx聚合本次会话全部控件与采集状态） */
    void buildFaceEnrollHeader(const User& user, QVBoxLayout* cl);
    void buildFaceEnrollBody(FaceEnrollCtx& ctx, QVBoxLayout* cl);
    void buildFaceEnrollButtons(FaceEnrollCtx& ctx);
    void connectFaceEnrollFlow(FaceEnrollCtx& ctx);
    void onFacePostureTick(FaceEnrollCtx& ctx);
    void onFacePostureReply(FaceEnrollCtx& ctx, QNetworkReply* reply);
    void onFaceCaptureReady(FaceEnrollCtx& ctx, double confidence);
    void onFaceConfirmSave(FaceEnrollCtx& ctx);
    void showFaceDuplicateHint(FaceEnrollCtx& ctx, const QString& ownerText, double similarity);

    // 表头筛选
    FilterHeaderView* m_filterHeader = nullptr;  // 自绘筛选三角的表头视图
    TableHeaderFilter* m_nameHeaderFilter = nullptr;  // 姓名多选筛选
    TableHeaderFilter* m_roleHeaderFilter = nullptr;  // 角色单选筛选
    QStringList m_selectedNames;    // 勾选的姓名，空=不过滤
    QString m_roleFilterValue;      // 角色库值(SC::ROLE_ADMIN/ROLE_USER)，空=不过滤
    QPushButton* m_addBtn = nullptr;

    // 表格
    QTableWidget* m_table;

    // 分页
    PaginationBar* m_paginationBar = nullptr;  // 通用分页栏
    int m_currentPage = 1;
    int m_pageSize = 20;
    int m_totalRecords = 0;

    // 用户弹窗：BaseDialog统一圆角风格
    BaseDialog* m_userDialog = nullptr;
    QLineEdit* m_dlgRealName = nullptr;
    QLineEdit* m_dlgPassword = nullptr;  // 初始化为nullptr防野指针崩溃
    QFrame* m_dlgPasswordFrame = nullptr;  // 密码输入框容器(含⌨按钮)
    QWidget* m_dlgPasswordRow = nullptr;   // 密码整行容器（新增与编辑均隐藏：口令不经过管理员代设）
    QPushButton* m_dlgResetPwdBtn = nullptr;  // 编辑态显示的一键重置口令按钮
    QPushButton* m_dlgFaceBtn = nullptr;      // 编辑态的人脸录入/查看按钮
    bool m_dlgFaceEnrolled = false;           // 当前编辑用户是否已录入人脸
    // 角色为按钮组（2选1：普通用户/管理员）
    QPushButton* m_dlgRoleBtn1 = nullptr;  // 普通用户
    QPushButton* m_dlgRoleBtn2 = nullptr;  // 管理员
    int m_dlgRoleMode = 0;  // 0=普通用户, 1=管理员
    QPushButton* m_dlgSaveBtn = nullptr;
    int m_editUserId = 0;
    int m_currentUserId = 0;  // 当前登录用户ID，禁止删除自身
    QString m_currentUsername;  // 当前登录账号；内置维护账号可删除管理员

    // 字母软键盘(弹窗用户名输入)
    SoftKeyboard* m_softKeyboard = nullptr;
    bool m_keyboardForSearch = false;  // 弹窗姓名字段的键盘用途标记

    // 独立数字键盘 - 嵌入弹窗中，零穿透
    NumKeypad* m_numKeypad = nullptr;

    Ui::UserManagementPage* ui = nullptr;  // 静态布局（UserManagementPage.ui）
};
