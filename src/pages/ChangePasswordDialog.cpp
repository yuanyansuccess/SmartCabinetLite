/**
 * @file ChangePasswordDialog.cpp
 * @brief 密码登录页自助修改密码对话框实现
 * @author 袁燕
 */
#include "ChangePasswordDialog.h"
#include "components/NumKeypad.h"
#include "components/MessageDialog.h"
#include "components/DelayedComboBox.h"
#include "controller/UserController.h"
#include "common/Constants.h"
#include "common/UserInputValidator.h"
#include "utils/StyleHelper.h"
#include "utils/LayoutHelper.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QPushButton>

/**
 * @brief 构造修改密码对话框
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
ChangePasswordDialog::ChangePasswordDialog(QWidget* parent)
    : BaseDialog(parent, 520) {
    setDialogTitle(QStringLiteral("修改密码"));
    setMinimumHeight(520);
    setupContent();  // 基类不自动调用，需子类显式构建内容
}

ChangePasswordDialog::~ChangePasswordDialog() = default;

/**
 * @brief 构建对话框内容：姓名下拉框、三行密码输入、规则提示、安全键盘与底部按钮
 */
void ChangePasswordDialog::setupContent() {
    auto* cl = contentLayout();
    cl->setSpacing(12);

    auto* hint = new QLabel(QStringLiteral("请选择用户并输入当前密码，验证通过后设置新密码"));
    hint->setWordWrap(true);
    hint->setStyleSheet(StyleHelper::textStyle(StyleHelper::Token::FontLabel,
                                               StyleHelper::textBody(), 600));
    cl->addWidget(hint);

    buildUserCombo();
    cl->addWidget(buildPasswordRow(QStringLiteral("当前密码"), &m_oldPwdEdit));
    cl->addWidget(buildPasswordRow(QStringLiteral("新密码"), &m_newPwdEdit));
    cl->addWidget(buildPasswordRow(QStringLiteral("确认新密码"), &m_confirmPwdEdit));

    auto* rule = new QLabel(common::passwordRuleText());
    rule->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#999;background:transparent;");
    cl->addWidget(rule);

    m_errorLabel = new QLabel();
    m_errorLabel->setWordWrap(true);
    m_errorLabel->setVisible(false);
    m_errorLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";color:#e74c3c;background:transparent;padding:4px 0;");
    cl->addWidget(m_errorLabel);

    m_keypad = new NumKeypad(this);
    m_keypad->setShuffle(true);
    m_keypad->setShowPassword(false);
    connect(m_keypad, &NumKeypad::confirmed, this, [this]() { m_keypad->hide(); });
    connect(m_keypad, &NumKeypad::cancelled, this, [this]() { m_keypad->hide(); });

    auto* bl = buttonLayout();
    LayoutHelper::clearItems(bl);
    bl->addStretch();

    auto* cancelBtn = new QPushButton(QStringLiteral("取消"));
    cancelBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    cancelBtn->setMinimumWidth(120);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setStyleSheet(
        "QPushButton{background:#fff;color:#666;border:2px solid #ddd;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontInput) + ";font-weight:600;}"
        "QPushButton:hover{background:#f5f5f5;}");
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);

    auto* okBtn = new QPushButton(QStringLiteral("确认修改"));
    okBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    okBtn->setMinimumWidth(120);
    okBtn->setCursor(Qt::PointingHandCursor);
    okBtn->setStyleSheet(
        "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontInput) + ";font-weight:700;}"
        "QPushButton:hover{background:#3d8ae0;}");
    connect(okBtn, &QPushButton::clicked, this, &ChangePasswordDialog::onSubmit);

    bl->addWidget(cancelBtn);
    bl->addWidget(okBtn);
}

/**
 * @brief 构建姓名下拉框：标签+圆角下拉框，展开后点选用户
 */
void ChangePasswordDialog::buildUserCombo() {
    auto* label = new QLabel(QStringLiteral("姓名"));
    label->setStyleSheet(StyleHelper::labelText());
    contentLayout()->addWidget(label);

    m_userCombo = new DelayedComboBox();
    m_userCombo->setObjectName(QStringLiteral("changeUserCombo"));
    m_userCombo->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_userCombo->setCursor(Qt::PointingHandCursor);
    m_userCombo->setStyleSheet(
        "QComboBox{border:2px solid " + StyleHelper::borderColor() +
        ";border-radius:12px;padding:0 16px;" + StyleHelper::fontSize(StyleHelper::Token::FontInput) +
        "color:" + StyleHelper::textColor() +
        ";background:" + StyleHelper::whiteColor() +
        ";min-height:" + QString::number(StyleHelper::Token::ControlHeightTouch) +
        "px;}"
        "QComboBox:hover{border-color:" + StyleHelper::primaryColor() + ";}"
        "QComboBox::drop-down{border:none;width:36px;}"
        "QComboBox QAbstractItemView{border:2px solid " + StyleHelper::borderColor() +
        ";border-radius:12px;background:" + StyleHelper::whiteColor() +
        ";" + StyleHelper::fontSize(StyleHelper::Token::FontInput) +
        "color:" + StyleHelper::textColor() +
        ";min-height:" + QString::number(StyleHelper::Token::ControlHeightTouch) + "px;}");
    loadUsers();
    contentLayout()->addWidget(m_userCombo);
}

/**
 * @brief 刷新姓名下拉框：仅列启用用户，显示姓名并携带用户编号
 */
void ChangePasswordDialog::loadUsers() {
    if (!m_userCombo) return;
    m_userCombo->clear();
    UserController ctrl;
    const UserController::PageResult result = ctrl.getUserList(
        1, SC::PAGE_SIZE_UNLIMITED, QString(), SC::USER_ACTIVE);
    for (const User& user : result.list) {
        m_userCombo->addItem(user.realName, user.userId);
    }
}

/**
 * @brief 构建一行密码输入控件（标签 + 只读输入框 + 键盘按钮）
 * @param label 行标题（当前密码/新密码/确认新密码）
 * @param out   [出参] 行内输入框指针，供提交时读取文本
 * @return 整行容器控件
 */
QWidget* ChangePasswordDialog::buildPasswordRow(const QString& label, QLineEdit** out) {
    auto* row = new QWidget();
    row->setStyleSheet("background:transparent;");
    auto* rl = new QHBoxLayout(row);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(12);

    auto* lbl = new QLabel(label);
    lbl->setStyleSheet(StyleHelper::labelText());
    lbl->setFixedWidth(88);
    lbl->setMinimumHeight(StyleHelper::Token::ControlHeight);
    lbl->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    auto* frame = new QFrame();
    frame->setAttribute(Qt::WA_StyledBackground, true);
    frame->setStyleSheet(
        "QFrame{border:2px solid #e0e0e0;border-radius:10px;background:#fff;min-height:48px;}");
    auto* fl = new QHBoxLayout(frame);
    fl->setContentsMargins(14, 0, 4, 0);
    fl->setSpacing(0);

    QLineEdit* edit = new QLineEdit();
    edit->setEchoMode(QLineEdit::Password);
    edit->setReadOnly(true);  // 只允许安全键盘输入，防止物理键盘窥视
    edit->setCursor(Qt::PointingHandCursor);
    edit->setStyleSheet(
        "QLineEdit{border:none;padding:0;" + StyleHelper::fontSize(StyleHelper::Token::FontInput) + ";color:#1a1a2e;background:transparent;}");
    fl->addWidget(edit, 1);

    auto* kbBtn = new QPushButton(QStringLiteral("⌨"));
    kbBtn->setFixedSize(48, 48);
    kbBtn->setCursor(Qt::PointingHandCursor);
    kbBtn->setStyleSheet(
        "QPushButton{border:none;border-radius:10px;" + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + ";background:transparent;color:#666;}"
        "QPushButton:hover{background:#e6f0ff;color:#4da3ff;}");
    connect(kbBtn, &QPushButton::clicked, this, [this, edit]() { openKeypad(edit); });
    fl->addWidget(kbBtn);

    rl->addWidget(lbl);
    rl->addWidget(frame, 1);
    *out = edit;
    return row;
}

/**
 * @brief 弹出安全键盘并绑定到指定输入框
 * @param edit 目标输入框
 */
void ChangePasswordDialog::openKeypad(QLineEdit* edit) {
    if (!m_keypad || !edit) return;
    m_keypad->setShuffle(true);
    m_keypad->setShowPassword(false);
    m_keypad->attach(edit);
    m_keypad->show();
}

/**
 * @brief 提交：逐项校验输入并调用控制器修改密码，成功弹提示后关闭对话框
 */
void ChangePasswordDialog::onSubmit() {
    if (m_keypad) m_keypad->hide();

    const int userId = m_userCombo ? m_userCombo->currentData().toInt() : 0;
    const QString oldPwd = m_oldPwdEdit ? m_oldPwdEdit->text() : QString();
    const QString newPwd = m_newPwdEdit ? m_newPwdEdit->text() : QString();
    const QString confirmPwd = m_confirmPwdEdit ? m_confirmPwdEdit->text() : QString();

    auto showError = [this](const QString& msg) {
        if (!m_errorLabel) return;
        m_errorLabel->setText(msg);
        m_errorLabel->setVisible(true);
    };

    if (userId <= 0) { showError(QStringLiteral("请选择用户")); return; }
    if (oldPwd.isEmpty()) { showError(QStringLiteral("请输入当前密码")); return; }
    if (newPwd.isEmpty()) { showError(QStringLiteral("请输入新密码")); return; }
    if (newPwd.length() < SC::PASSWORD_MIN_LENGTH) {
        showError(common::passwordTooShortText());
        return;
    }
    if (newPwd.length() > SC::PASSWORD_MAX_LENGTH) {
        showError(common::passwordTooLongText());
        return;
    }
    if (newPwd == SC::DEFAULT_INIT_PASSWORD) {
        showError(QStringLiteral("不能使用初始密码"));
        return;
    }
    if (newPwd == oldPwd) {
        showError(QStringLiteral("新密码不能与当前密码相同"));
        return;
    }
    if (newPwd != confirmPwd) {
        showError(QStringLiteral("两次输入不一致"));
        return;
    }

    if (m_errorLabel) m_errorLabel->setVisible(false);

    UserController ctrl;
    const bool ok = ctrl.changePassword(userId, oldPwd, newPwd);
    if (!ok) {
        showError(QStringLiteral("当前密码不正确或密码修改失败，请重试"));
        return;
    }
    MessageDialog::showSuccess(this, QStringLiteral("修改成功"),
                               QStringLiteral("请用新密码登录"));
    accept();
}
