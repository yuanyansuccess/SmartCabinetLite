/**
 * @file SystemSettingsPage.cpp
 * @brief 系统设置页面实现：六项设置平铺、数值项数字键盘录入、自动备份按天调度
 * @author 袁燕
 */

#include "SystemSettingsPage.h"
#include "utils/StyleHelper.h"
#include "components/FormFactory.h"  // 表单控件工厂（收敛重复lambda）
#include "components/NumKeypad.h"  // 数值项数字键盘
#include "common/AppConfig.h"  // 配置读写
#include "common/Constants.h"  // 本页使用的配置常量
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include "components/MessageDialog.h"
#include <QDebug>
#include <QFrame>
#include <QScrollArea>
#include <QSpinBox>
#include <QSlider>
#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollBar>
#include <QShowEvent>  // 页面切换还原
#include <QHideEvent>


/**
 * @brief 构造函数，初始化 SystemSettingsPage 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
SystemSettingsPage::SystemSettingsPage(QWidget* parent) : QWidget(parent) {
    setupUI();
}

/**
 * @brief 构建页面界面：六项设置平铺面板（保存按钮在面板标题行右侧）
 */
void SystemSettingsPage::setupUI() {
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(24, 24, 24, 24);
    mainLayout->setSpacing(16);

    // 设置内容统一放一个可滚动面板，六项一次呈现，不再分页切换
    auto* scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setStyleSheet("QScrollArea{background:transparent;border:none;}"
                          "QScrollBar:vertical{width:8px;background:#f5f5f5;border-radius:4px;}"
                          "QScrollBar::handle:vertical{background:#ccc;border-radius:4px;min-height:40px;}"
                          "QScrollBar::add-line:vertical,QScrollBar::sub-line:vertical{height:0px;}");
    scroll->setWidget(createSettingsPanel());
    mainLayout->addWidget(scroll, 1);

    // 数字键盘：数值输入框共用，点击输入框时弹出
    m_numKeypad = new NumKeypad(this);
    m_numKeypad->setShuffle(false);
    // 数值项需看到明文：该键盘 true=明文显示，false=按密码画圆点
    m_numKeypad->setShowPassword(true);
    connect(m_numKeypad, &NumKeypad::confirmed, this, [this]() { m_numKeypad->hide(); });
    connect(m_numKeypad, &NumKeypad::cancelled, this, [this]() { m_numKeypad->hide(); });
}

/**
 * @brief 点击数值输入框时弹出数字键盘
 * @param target 已绑定的只读输入框
 */
void SystemSettingsPage::openNumberKeypad(QLineEdit* target) {
    if (!m_numKeypad || !target) return;
    // 数字键盘为追加输入，先清空再录入，避免新值拼到旧值后面
    m_numKeypad->attach(target);
    m_numKeypad->clear();
    m_numKeypad->show();
}

/**
 * @brief 事件过滤器：数值输入框点击时弹出数字键盘
 * @param watched 事件接收对象，此处为各数值输入框
 * @param event 事件对象，由 Qt 事件系统传入
 * @return 已处理返回 true，其余交基类处理
 */
bool SystemSettingsPage::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseButtonPress) {
        auto* edit = qobject_cast<QLineEdit*>(watched);
        if (edit && (edit == m_overdueEdit || edit == m_idleLogoutEdit
                     || edit == m_brightnessEdit || edit == m_backupPeriodEdit)) {
            openNumberKeypad(edit);
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

/**
 * @brief SystemSettingsPage::refresh 的业务实现
 */
void SystemSettingsPage::refresh() {
}

/**
 * @brief 保存全部设置：写入配置、立即应用亮度、按需触发一次备份
 */
void SystemSettingsPage::onSaveAll() {
    if (!saveConfigToIni()) return;
    applyDisplayBrightness(m_brightnessEdit->text().toInt());
    if (m_autoBackupCheck->isChecked()) {
        performDatabaseBackup();
    }
    MessageDialog::showSuccess(this, QStringLiteral("成功"), QStringLiteral("全部设置已保存到本地配置文件"));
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
    if (!m_overdueEdit || m_overdueEdit->text().toInt() != m_snapshot.overdueHours) return true;
    if (!m_idleLogoutEdit || m_idleLogoutEdit->text().toInt() != m_snapshot.idleLogoutMinutes) return true;
    if (!m_brightnessEdit || m_brightnessEdit->text().toInt() != m_snapshot.brightness) return true;

    if (!m_autoBackupCheck || m_autoBackupCheck->isChecked() != m_snapshot.autoBackup) return true;
    if (!m_backupPeriodEdit || m_backupPeriodEdit->text().toInt() != m_snapshot.backupPeriodDays) return true;
    if (!m_backupPathEdit || m_backupPathEdit->text() != m_snapshot.backupPath) return true;

    return false;  // 无修改
}

/**
 * @brief 从本地INI文件加载配置到UI控件
 */
void SystemSettingsPage::loadConfigFromIni() {
    auto& cfg = AppConfig::instance();

    m_overdueEdit->setText(QString::number(cfg.alertOverdueHours()));
    m_idleLogoutEdit->setText(QString::number(cfg.idleLogoutMinutes()));
    m_brightnessEdit->setText(QString::number(cfg.borrowBrightness()));

    m_autoBackupCheck->setChecked(cfg.backupAutoEnabled());
    m_backupPeriodEdit->setText(QString::number(cfg.backupPeriod()));
    m_backupPathEdit->setText(cfg.backupPath());
}

/**
 * @brief 将当前UI值全部写入本地INI文件
 * @return 操作是否成功（true=成功，false=失败）
 */
bool SystemSettingsPage::saveConfigToIni() {
    auto& cfg = AppConfig::instance();

    // 数值框由数字键盘录入，保存时钳制到业务范围，空串按默认处理
    const int overdue = qBound(1, m_overdueEdit->text().toInt(), 168);
    const int idleLogout = qBound(SC::IDLE_LOGOUT_MIN_MINUTES,
                                  m_idleLogoutEdit->text().toInt(), SC::IDLE_LOGOUT_MAX_MINUTES);
    const int brightness = qBound(SC::BRIGHTNESS_MIN_PERCENT,
                                  m_brightnessEdit->text().toInt(), SC::BRIGHTNESS_MAX_PERCENT);
    const int periodDays = qBound(SC::BACKUP_PERIOD_MIN_DAYS,
                                  m_backupPeriodEdit->text().toInt(), SC::BACKUP_PERIOD_MAX_DAYS);

    cfg.setAlertOverdueHours(overdue);
    cfg.setIdleLogoutMinutes(idleLogout);
    cfg.setBorrowBrightness(brightness);
    cfg.setBackupAutoEnabled(m_autoBackupCheck->isChecked());
    cfg.setBackupPeriod(periodDays);
    cfg.setBackupPath(m_backupPathEdit->text());

    cfg.save();
    // 回写规范化后的数值，保证界面与落盘一致
    m_overdueEdit->setText(QString::number(overdue));
    m_idleLogoutEdit->setText(QString::number(idleLogout));
    m_brightnessEdit->setText(QString::number(brightness));
    m_backupPeriodEdit->setText(QString::number(periodDays));
    snapshotSettings();
    return true;
}

/**
 * @brief 备份当前所有UI控件的值到快照
 */
void SystemSettingsPage::snapshotSettings() {
    m_snapshot.overdueHours = m_overdueEdit ? m_overdueEdit->text().toInt() : SC::ALERT_OVERDUE_HOURS;
    m_snapshot.idleLogoutMinutes = m_idleLogoutEdit ? m_idleLogoutEdit->text().toInt() : SC::IDLE_LOGOUT_MINUTES;
    m_snapshot.brightness = m_brightnessEdit ? m_brightnessEdit->text().toInt() : SC::BORROW_BRIGHTNESS;

    m_snapshot.autoBackup = m_autoBackupCheck ? m_autoBackupCheck->isChecked() : true;
    m_snapshot.backupPeriodDays = m_backupPeriodEdit ? m_backupPeriodEdit->text().toInt() : SC::BACKUP_PERIOD;
    m_snapshot.backupPath = m_backupPathEdit ? m_backupPathEdit->text() : SC::defaultBackupPath();
}
