/**
 * @file LoginPage.cpp
 * @brief 登录页面实现 - 双栏布局+刷脸登录+密码降级 (1:1复刻Vue版Login.vue)
 * @author 袁燕
 *
 * 完善BS端复刻：接入状态圆点、陌生人卡片、密码表单提示
 * 人脸识别走后端服务：采集人脸图像交后端提取特征并做余弦比对
 */
#include "LoginPage.h"
#include "components/FaceCameraWidget.h"
#include "components/NumKeypad.h"
#include "utils/StyleHelper.h"
#include "services/AuthService.h"
#include "services/FaceRecognitionService.h"
#include "components/MessageDialog.h"  // 锁定警示弹窗（表单红字外的醒目提示）
#include "pages/ForgotPasswordDialog.h"  // 忘记密码（刷脸验证后自助改密）
#include "pages/ChangePasswordDialog.h"  // 修改密码（选择用户+校验当前密码）
#include "controller/UserController.h"  // 姓名下拉框加载启用用户
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QStackedWidget>
#include <QSpacerItem>
#include <QDialog>
#include <QFrame>
#include <QFile>
#include <QMouseEvent>
#include <QDateTime>
#include <QDebug>
#include <QRegularExpression>
#include <QPixmap>
#include <QCoreApplication>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QApplication>  // qApp->quit()退出系统
#include "common/Constants.h"
#include "common/UserInputValidator.h"  // 口令校验规则及提示文案

/**
 * @brief 构造函数，初始化 LoginPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
LoginPage::LoginPage(QWidget* parent) : QWidget(parent),
    m_faceCamera(nullptr) {
    // 暗蓝渐变背景 (复刻Vue版) stop0.4与Vue版40%断点一致
    setStyleSheet("background:qlineargradient(x1:0,y1:0,x2:1,y2:1,stop:0 #0d1b2a,stop:0.4 #162d45,stop:1 #1e3f5e);");
    setupUI();

    // 密码输入使用数字键盘
    m_numKeypad = new NumKeypad(this);
    connect(m_numKeypad, &NumKeypad::confirmed, this, [this]() {
        m_numKeypad->hide();
        if (m_passwordEdit->text().length() >= 6) {
            // 注意：不能在软键盘 mouseReleaseEvent 事件派发过程中
            // 同步执行 onPasswordLogin()。该函数会发出 loginSuccess → MainWindow::onLoginSuccess，
            // 后者内部还有模态对话框的嵌套事件循环；而此刻键盘面板窗口正在派发鼠标事件，
            // 叠加 hide() 的窗口拆装，Qt 内部状态不一致 → onLoginSuccess 内第一处 Qt 调用
            // （m_topBar->refreshVersionLabel()）崩溃（0xC0000005 读取 0xFFFFFFFFFFFFFFFF）。
            // 事件派发结束后的下一轮执行，登录流程在干净的窗口状态下运行。
            QTimer::singleShot(0, this, &LoginPage::onPasswordLogin);
        }
    });
    connect(m_numKeypad, &NumKeypad::cancelled, this, [this]() {
        m_numKeypad->hide();
    });

    m_timeoutTimer = new QTimer(this);
    m_timeoutTimer->setSingleShot(true);
    m_autoJumpTimer = new QTimer(this);
    m_autoJumpTimer->setSingleShot(true);

    // 密码登录锁定倒计时：锁定期间每秒刷新剩余时间提示，到期自动恢复可输入状态
    m_lockCountdownTimer = new QTimer(this);
    m_lockCountdownTimer->setInterval(SC::UI_LOCK_COUNTDOWN_MS);
    connect(m_lockCountdownTimer, &QTimer::timeout, this, [this]() {
        qint64 remainMs = 0;
        if (!AuthService::isPasswordLoginLocked(&remainMs)) {
            // 锁定到期：停止刷新并给出恢复提示
            m_lockCountdownTimer->stop();
            showFormNotice(QStringLiteral("密码登录已恢复，请输入姓名和密码"));
            return;
        }
        m_errorLabel->setText(QStringLiteral("密码登录已锁定，请%1后重试，或刷脸登录")
                                  .arg(AuthService::lockRemainText(remainMs)));
    });
    connect(m_autoJumpTimer, &QTimer::timeout, this, [this]() {
        if (m_destroying) return;  // 析构保护
        if (!m_pendingUser.isEmpty())
            emit loginSuccess(m_pendingUser);
    });
}

LoginPage::~LoginPage() {
    // 析构期间必须标记+断开所有信号，防止Qt递归删除子对象时信号触发访问半销毁的this
    m_destroying = true;

    // 1. 停止所有定时器
    m_timeoutTimer->stop();
    m_autoJumpTimer->stop();
    m_lockCountdownTimer->stop();
    if (m_dotBlinkTimer) {
        m_dotBlinkTimer->stop();
    }

    // 2. 断开摄像头和数字键盘的信号（防止析构期间回调触发）
    if (m_faceCamera) {
        m_faceCamera->disconnect();
        m_faceCamera->stopCamera();
    }
    if (m_numKeypad) {
        m_numKeypad->disconnect();
    }

    // 3. 断开LoginPage自身所有信号连接（阻断lambda回调）
    disconnect();

    // 4. 清理闪烁定时器（已经stopped + disconnected，安全delete）
    delete m_dotBlinkTimer;
    m_dotBlinkTimer = nullptr;
}


// ==============================================================
// 【④ 姓名+密码登录
//   姓名/密码输入、软键盘、登录校验
// ==============================================================
/**
 * @brief 加载启用用户到姓名下拉框，显示姓名、itemData 存登录账号
 * @note 通过 UserController 取数，不直连数据库；刷新时尽量保留已选项
 */
void LoginPage::loadUserCombo() {
    if (!m_userCombo) return;
    const QString currentUsername = m_userCombo->currentData().toString();
    m_userCombo->clear();
    UserController ctrl;
    const UserController::PageResult result = ctrl.getUserList(
        1, SC::PAGE_SIZE_UNLIMITED, QString(), SC::USER_ACTIVE);
    int selectedIndex = -1;
    for (const User& user : result.list) {
        const int index = m_userCombo->count();
        m_userCombo->addItem(user.realName, user.username);
        if (user.username == currentUsername) selectedIndex = index;
    }
    if (selectedIndex >= 0) m_userCombo->setCurrentIndex(selectedIndex);
}

/**
 * @brief 处理口令输入框点击事件
 */
void LoginPage::onPasswordFieldClicked() {
    m_activeField = "password";
    // NumKeypad作为顶层Popup弹窗显示，不受布局约束
    if (m_numKeypad) {
        m_numKeypad->setShuffle(true);
        m_numKeypad->setShowPassword(false);
        m_numKeypad->attach(m_passwordEdit);
        m_numKeypad->show();
    }
}

/**
 * @brief 显示红色错误提示
 * @param text 提示文案
 * @note 登录失败与密码锁定警示共用同一红色样式，保证提示条样式单一来源
 */
void LoginPage::showFormError(const QString& text) {
    m_errorLabel->setStyleSheet(
        QString("color:%1; " + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + "; font-weight:600; background:transparent; margin-bottom:14px;")
            .arg(StyleHelper::dangerColor()));
    m_errorLabel->setText(text);
    m_errorLabel->setVisible(true);
}

/**
 * @brief 显示绿色操作提示
 * @param text 提示文案
 * @note 用于密码重置成功、锁定解除等正向反馈
 */
void LoginPage::showFormNotice(const QString& text) {
    m_errorLabel->setStyleSheet(
        "color:#389e0d; " + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + "; font-weight:600; background:transparent; margin-bottom:14px;");
    m_errorLabel->setText(text);
    m_errorLabel->setVisible(true);
}

/**
 * @brief 处理口令
 */
void LoginPage::onPasswordLogin() {
    // 防爆破锁定检查：锁定期内不发起密码校验，展示剩余时间并保持倒计时刷新
    qint64 remainMs = 0;
    if (AuthService::isPasswordLoginLocked(&remainMs)) {
        if (m_numKeypad) m_numKeypad->hide();  // 收起软键盘（全屏遮罩会盖住表单红字）
        m_passwordEdit->clear();
        const QString lockMsg = QStringLiteral("密码登录已锁定，请%1后重试，或改用刷脸登录")
                                    .arg(AuthService::lockRemainText(remainMs));
        showFormError(lockMsg);
        // 弹窗强提醒：触屏操作视线集中在软键盘上，仅靠表单顶部一行小红字
        // 操作员感知不到已进入锁定期，会继续盲试密码
        MessageDialog::showWarning(this, QStringLiteral("密码登录已锁定"), lockMsg);
        if (!m_lockCountdownTimer->isActive()) m_lockCountdownTimer->start();
        return;
    }
    m_lockCountdownTimer->stop();

    const QString username = m_userCombo ? m_userCombo->currentData().toString() : QString();
    const QString password = m_passwordEdit->text();

    // 姓名从下拉框选取，选中项的登录账号为空说明尚未选择用户
    if (username.isEmpty()) {
        m_errorLabel->setText(QStringLiteral("请选择用户"));
        m_errorLabel->setVisible(true);
        return;
    }
    if (password.isEmpty()) {
        m_errorLabel->setText(QStringLiteral("请输入密码"));
        m_errorLabel->setVisible(true);
        return;
    }
    if (password.length() < SC::PASSWORD_MIN_LENGTH) {
        m_errorLabel->setText(common::passwordTooShortText());
        m_errorLabel->setVisible(true);
        return;
    }

    m_errorLabel->setVisible(false);

    // 调用认证服务
    AuthService svc;
    auto r = svc.login(username, password);
    if (r.success) {
        emit loginSuccess(r.user);
    } else {
        // 登录失败：清空密码+显示错误
        // 失败提示固定为红色，"密码已重置"的成功绿色样式不能残留到此处
        showFormError(r.message.isEmpty() ? QStringLiteral("姓名或密码错误") : r.message);
        m_passwordEdit->clear();
        if (r.locked) {
            // 本次失败恰好触发整机锁定：弹窗强提醒并停止失败后的键盘自动弹出，
            // 锁定期内继续输密码没有意义，倒计时由下方定时器每秒刷新剩余时间
            if (m_numKeypad) m_numKeypad->hide();
            MessageDialog::showWarning(this, QStringLiteral("密码登录已锁定"), r.message);
            if (!m_lockCountdownTimer->isActive()) m_lockCountdownTimer->start();
            return;
        }
        // 自动弹出密码键盘便于重试
        // Linux/麒麟上Popup窗口可能不显示，延迟更长并确保键盘可见
        QTimer::singleShot(SC::UI_LOGIN_FAIL_KEYBOARD_DELAY_MS, this, [this]() {
            if (m_numKeypad) {
                m_numKeypad->hide();
            }
            onPasswordFieldClicked();
        });
    }
}

/**
 * @brief 忘记密码：弹刷脸验证对话框，验证通过后由用户自助设置新密码
 * @note 重置成功后清空密码框并提示使用新密码登录；验证失败或取消时保持原输入状态
 */
void LoginPage::onForgotPassword() {
    // 先收起数字键盘，避免键盘窗口残留遮挡对话框
    if (m_numKeypad) m_numKeypad->hide();

    ForgotPasswordDialog dlg(this);
    dlg.exec();

    if (dlg.passwordReset()) {
        m_passwordEdit->clear();
        showFormNotice(QStringLiteral("密码已重置，请使用新密码登录"));
    }
}

/**
 * @brief 修改密码：弹对话框选择用户，校验当前密码后自助修改
 * @note 先收起数字键盘，避免全屏遮罩窗口残留遮挡模态对话框
 */
void LoginPage::onChangePassword() {
    if (m_numKeypad) m_numKeypad->hide();

    ChangePasswordDialog dlg(this);
    dlg.exec();
}


// ==============================================================
// 【⑤ 登录模式切换与页面状态重置
//   人脸 ⇄ 密码 切换、失败后复位、重新尝试
// ==============================================================
/// 重置所有登录状态——退出登录/登出后清除上一用户的所有残留信息
/// @details 清除成功/陌生人卡片、自动跳转定时器与摄像头状态，保证每次回到
/// 登录页都从干净的初始状态开始。
void LoginPage::resetPageState() {
    // 1. 停止所有定时器（防止退出后autoJumpTimer触发登录）
    m_autoJumpTimer->stop();
    m_timeoutTimer->stop();
    // 倒计时只负责刷新提示，锁定状态存于AuthService不受页面复位影响：
    // 注销/锁屏回登录页后再次点登录仍会重新提示剩余锁定时间
    m_lockCountdownTimer->stop();
    stopDotBlink();

    // 2. 停止人脸识别和摄像头
    stopFaceRecognition();
    m_passwordMode = false;  // 复位密码模式标志，后续重启识别后回调恢复正常写状态

    // 3. 清空待登录用户（防止下次自动跳转）
    m_pendingUser = QJsonObject();
    m_isVerifying = false;

    // 4. 隐藏所有结果面板（成功/陌生人/密码表单/错误提示）
    m_successBox->setVisible(false);
    m_strangerBox->setVisible(false);
    m_passwordForm->setVisible(false);
    m_errorLabel->setVisible(false);
    m_tryFaceBtn->setVisible(false);

    // 5. 恢复人脸摄像头区域可见+隐藏所有状态圆圈+文字
    if (m_cameraWrap) m_cameraWrap->setVisible(true);
    m_faceCamera->setVisible(true);
    if (m_statusCircleSuccess) m_statusCircleSuccess->setVisible(false);
    if (m_statusCircleFail) m_statusCircleFail->setVisible(false);
    if (m_statusCircleStranger) m_statusCircleStranger->setVisible(false);
    if (m_failStatusText) m_failStatusText->setVisible(false);
    if (m_strangerStatusText) m_strangerStatusText->setVisible(false);
    m_altLoginHint->setVisible(true);
    m_altLoginHint->setText(QStringLiteral("🔑 使用姓名+密码登录"));

    // 6. 重置状态文字（恢复初始文案）
    m_subtitleLabel->setText(QStringLiteral("请面向摄像头"));
    m_welcomeLabel->setText(QStringLiteral("欢迎使用"));
    setScanStatus(QStringLiteral("请对准摄像头"), 0);
    m_captureProgress->setVisible(false);

    // 7. 重置状态圆点为蓝色
    setStatusDot("background:#4da3ff;");

    // 8. 清空所有输入和采集数据
    clearAllForms();

    // 9. 隐藏密码键盘（如果正在显示）
    if (m_numKeypad) {
        m_numKeypad->hide();
    }
    m_activeField.clear();

    // 10. 延迟重新启动人脸识别（与构造函数中的延迟一致；relogin=false=首次登录场景）
    QTimer::singleShot(SC::FACE_RETRY_DELAY_MS, this, [this]() { startFaceRecognition(false); });
}

/// 清除所有表单输入和采集数据
void LoginPage::clearAllForms() {
    if (m_userCombo && m_userCombo->count() > 0) m_userCombo->setCurrentIndex(0);
    if (m_passwordEdit) m_passwordEdit->clear();
    m_samples.clear();
    m_captureCount = 0;
    m_faceResult = FaceResult::Scanning;
    m_verifyBudget = 0;        // 切换登录模式时重置采样预算
    m_verifyStartMs = 0;
}

/**
 * @brief 切换到密码登录
 */
void LoginPage::switchToPasswordLogin() {
    // 先置密码模式标志：切换后异步在途的人脸采集回调仍会到达，
    // 必须让所有回调改写界面状态的路径失效（onFaceCaptured/setScanStatus等均有此判断）
    m_passwordMode = true;
    stopFaceRecognition();
    setFaceResult(FaceResult::Fail);
    stopDotBlink();
    // 状态行（圆点+提示文字）是人脸识别专用指示，密码登录页整行隐藏
    if (m_statusDot) m_statusDot->hide();
    if (m_cameraStatusText) m_cameraStatusText->hide();
    // 主动切换登录方式不是错误：只留一句引导文案，
    // 避免错误栏、标题、状态栏三处控件重复告知"改用姓名+密码登录"
    m_errorLabel->setVisible(false);
    m_subtitleLabel->setText(QStringLiteral("请输入姓名+密码"));
}

/**
 * @brief 处理人脸
 */
void LoginPage::onTryFaceAgain() {
    if (m_faceResult == FaceResult::Fail || m_faceResult == FaceResult::NoCamera) {
        // 当前在密码模式，切换回人脸识别
        retryFace();
    } else {
        // 当前在人脸模式，切到密码模式
        switchToPasswordLogin();
    }
}

/**
 * @brief 重新尝试人脸识别
 */
void LoginPage::retryFace() {
    // 用户主动点击重试 → 清除注销抑制，立即恢复识别
    m_logoutSuppressed = false;
    m_logoutSuppressUntilMs = 0;
    m_errorLabel->setVisible(false);
    if (m_userCombo && m_userCombo->count() > 0) m_userCombo->setCurrentIndex(0);
    m_passwordEdit->clear();
    m_captureCount = 0;
    m_samples.clear();
    m_isVerifying = false;
    m_verifyBudget = 0;        // 重新尝试时重置采样预算
    m_verifyStartMs = 0;
    m_strangerBox->setVisible(false);
    startFaceRecognition();
}


/**
 * @brief 页面显示事件：恢复人脸识别、刷新用户下拉、定位退出按钮
 * @param event 事件对象，由 Qt 事件系统传入
 */
void LoginPage::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    // 每次显示都刷新用户下拉：覆盖注销期间新增/启用的用户（构造时只加载一次会过期）
    loadUserCombo();
    // 回到登录页且识别未运行（注销后）→ 自动恢复人脸识别，避免摄像头停着不工作
    if (!m_faceRecognitionActive) {
        qInfo() << "[LoginPage] showEvent: face recognition inactive, restarting...";
        startFaceRecognition();
    }
    // 窗口显示时立即定位退出按钮到右上角
    if (m_exitBtn) {
        m_exitBtn->move(this->width() - 60, 12);
        m_exitBtn->raise();
    }
}

/**
 * @brief 窗口尺寸变化事件处理：按新尺寸重排摄像头预览
 * @param event 尺寸变化事件
 */
void LoginPage::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (m_exitBtn) {
        m_exitBtn->move(this->width() - 60, 12);
        m_exitBtn->raise();
    }
}

/**
 * @brief 处理系统
 */
void LoginPage::onExitSystem() {
    auto* dlg = new QDialog(this);
    dlg->setWindowTitle(QStringLiteral("退出确认"));
    dlg->setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    dlg->setAttribute(Qt::WA_StyledBackground, true);
    dlg->setStyleSheet("background:#ffffff; border-radius:16px;");
    dlg->setFixedSize(380, 220);

    auto* layout = new QVBoxLayout(dlg);
    layout->setContentsMargins(32, 28, 32, 24);
    layout->setSpacing(20);

    auto* titleLabel = new QLabel(QStringLiteral("确认退出系统？"));
    titleLabel->setAlignment(Qt::AlignCenter);
    titleLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontHeading) + "; font-weight:700; color:#1a1a2e; background:transparent;");
    layout->addWidget(titleLabel);

    auto* descLabel = new QLabel(QStringLiteral("退出后将关闭整个应用程序"));
    descLabel->setAlignment(Qt::AlignCenter);
    descLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + "; color:#888888; background:transparent;");
    layout->addWidget(descLabel);

    layout->addStretch();

    auto* btnRow = new QHBoxLayout();
    btnRow->setSpacing(16);

    auto* cancelBtn = new QPushButton(QStringLiteral("取消"));
    cancelBtn->setMinimumHeight(StyleHelper::Token::ControlHeight);
    cancelBtn->setMinimumWidth(120);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setStyleSheet(
        "QPushButton{" + StyleHelper::fontSize(StyleHelper::Token::FontInput) + "; font-weight:500; color:#666666;"
        "background:#f0f0f0; border:none; border-radius:22px; padding:10px 24px;}"
        "QPushButton:hover{background:#e6e6e6;}"
        "QPushButton:pressed{background:#d9d9d9;}");
    connect(cancelBtn, &QPushButton::clicked, dlg, &QDialog::reject);

    auto* confirmBtn = new QPushButton(QStringLiteral("退出"));
    confirmBtn->setMinimumHeight(StyleHelper::Token::ControlHeight);
    confirmBtn->setMinimumWidth(120);
    confirmBtn->setCursor(Qt::PointingHandCursor);
    confirmBtn->setStyleSheet(
        "QPushButton{" + StyleHelper::fontSize(StyleHelper::Token::FontInput) + "; font-weight:600; color:#ffffff;"
        "background:#ff4d4f; border:none; border-radius:22px; padding:10px 24px;}"
        "QPushButton:hover{background:#e84448;}"
        "QPushButton:pressed{background:#d13b3f;}");
    connect(confirmBtn, &QPushButton::clicked, dlg, &QDialog::accept);

    btnRow->addWidget(cancelBtn);
    btnRow->addWidget(confirmBtn);
    layout->addLayout(btnRow);

    if (dlg->exec() == QDialog::Accepted) {
        stopFaceRecognition();
        qApp->quit();
    }
    delete dlg;
}

/**
 * @brief 处理陌生人确认 → 切换密码登录
 */
void LoginPage::handleStrangerConfirm() {
    qDebug() << "[LoginPage] Stranger confirmed, switching to password login";
    m_strangerBox->setVisible(false);
    switchToPasswordLogin();
}

/**
 * @brief 停止状态圆点闪烁
 */
void LoginPage::stopDotBlink() {
    if (m_dotBlinkTimer) {
        m_dotBlinkTimer->stop();
    }
}

/**
 * @brief 将人脸识别状态转换为可读名称
 * @param result 识别状态
 * @return 状态名称，仅用于日志展示
 */
QString LoginPage::faceResultName(FaceResult result) {
    switch (result) {
    case FaceResult::Idle:      return QStringLiteral("idle");
    case FaceResult::Scanning:  return QStringLiteral("scanning");
    case FaceResult::Capturing: return QStringLiteral("capturing");
    // success/stranger 与识别结果落库值同源，统一取 SC::FACE_RESULT_*；
    // 其余为登录状态机内部值，无对应落库字段，保持字面量
    case FaceResult::Success:   return SC::FACE_RESULT_SUCCESS;
    case FaceResult::Fail:      return QStringLiteral("fail");
    case FaceResult::Stranger:  return SC::FACE_RESULT_STRANGER;
    case FaceResult::NoCamera:  return QStringLiteral("no-camera");
    }
    return QStringLiteral("unknown");
}

/**
 * @brief
 * @param state 参数 state（类型与取值约束见函数签名）
 */
void LoginPage::setFaceResult(FaceResult state) {
    m_faceResult = state;
    if (state == FaceResult::Fail) {
        // 失败原因由密码表单顶部的错误栏承载，不再显示 180px 状态圈：
        // 8 寸屏高度有限，大圈与错误栏是重复信息，保留会把"忘记密码"等底部
        // 控件顶出可视区；重新刷脸与页面复位时会恢复摄像头区域显示
        if (m_cameraWrap) m_cameraWrap->setVisible(false);
        m_statusCircleSuccess->setVisible(false);
        m_statusCircleFail->setVisible(true);
        m_statusCircleStranger->setVisible(false);
        if (m_failStatusText) m_failStatusText->setVisible(true);
        if (m_strangerStatusText) m_strangerStatusText->setVisible(false);
        m_captureProgress->setVisible(false);
        m_altLoginHint->setVisible(false);
        m_passwordForm->setVisible(true);
        m_tryFaceBtn->setVisible(true);
        // 沿用Web版：失败状态红点 (dot-red)
        setStatusDot("background:#ff4d4f;");
    } else if (state == FaceResult::NoCamera) {
        // no-camera状态隐藏整个摄像头容器 (Web版无camera-area占位)
        if (m_cameraWrap) m_cameraWrap->setVisible(false);
        m_passwordForm->setVisible(true);
        m_tryFaceBtn->setVisible(true);
    }
}

/**
 * @brief 事件过滤器：拦截控件与窗口事件并转交专用处理
 * @param obj 被监视的对象
 * @param event 事件对象，由 Qt 事件系统传入
 * @return 操作是否成功（true=成功，false=失败）
 */
bool LoginPage::eventFilter(QObject* obj, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress) {
        // 姓名为下拉框由 Qt 自行展开，无需拦截；仅处理密码框唤起数字键盘
        if (obj == m_passwordEdit) {
            // 此刻若仍有活跃的 Qt::Popup 弹窗（如姓名下拉列表尚未完全收起），
            // 同轮事件里再弹键盘会与 popup 关闭竞态（键盘闪关/下拉闪关），
            // 延迟到下一轮事件循环再唤起键盘，错开同轮 popup 栈
            if (QApplication::activePopupWidget()) {
                QTimer::singleShot(0, this, &LoginPage::onPasswordFieldClicked);
                return true;
            }
            onPasswordFieldClicked();
            return true;
        }
    }
    return QWidget::eventFilter(obj, event);
}
