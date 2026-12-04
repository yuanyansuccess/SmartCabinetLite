/**
 * @file ChangePasswordDialog.h
 * @brief 密码登录页自助修改密码对话框：选择用户并校验当前密码后设置新密码
 * @author 袁燕
 */
#pragma once
#include "components/BaseDialog.h"
#include <QLineEdit>
#include <QLabel>
#include <QString>

class NumKeypad;
class QPushButton;
class QListWidget;
class DelayedComboBox;

class ChangePasswordDialog : public BaseDialog {
    Q_OBJECT
public:
    /// 构造修改密码对话框
    /// @param parent 父窗口
    explicit ChangePasswordDialog(QWidget* parent = nullptr);
    ~ChangePasswordDialog();

protected:
    /// 构建对话框内容（BaseDialog 钩子，子类构造末尾显式调用）
    void setupContent() override;

private slots:
    /// 提交：校验输入规则与当前密码，通过后写库并关闭对话框
    void onSubmit();

private:
    /// 构建姓名下拉框：列出启用用户，选中项的 data 为用户编号
    void buildUserCombo();
    /// 刷新姓名下拉框：仅列启用用户，显示姓名并携带用户编号
    void loadUsers();
    /// 构建单个密码输入行（只读输入框 + 安全键盘按钮）
    /// @param label 行标题（当前密码/新密码/确认新密码）
    /// @param out   [出参] 行内输入框指针，供提交时读取文本
    /// @return 整行容器控件
    QWidget* buildPasswordRow(const QString& label, QLineEdit** out);
    /// 弹出安全键盘并绑定到指定输入框
    /// @param edit 目标输入框
    void openKeypad(QLineEdit* edit);

    DelayedComboBox* m_userCombo = nullptr;
    QLineEdit* m_oldPwdEdit = nullptr;
    QLineEdit* m_newPwdEdit = nullptr;
    QLineEdit* m_confirmPwdEdit = nullptr;
    QLabel*    m_errorLabel = nullptr;
    NumKeypad* m_keypad = nullptr;
};
