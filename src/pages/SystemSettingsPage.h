/**
 * @file SystemSettingsPage.h
 * @brief 系统设置页面：六项设置平铺展示，数值项通过数字键盘录入
 * @author 袁燕
 *
 * 设置项：逾期告警阈值、无操作自动退出、屏幕亮度、自动备份、备份周期(每N天)、备份存储路径
 * 保存全部设置按钮位于面板标题行右侧
 */
#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QLineEdit>
#include <QPushButton>
#include <QCheckBox>
#include <functional>  // 备份完成回调（std::function）

class QVBoxLayout;
class QScrollArea;
class NumKeypad;

class SystemSettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SystemSettingsPage(QWidget* parent = nullptr);
    void refresh();

private slots:
    void onSaveAll();
    // 手动备份：立即执行一次数据库导出，不受自动备份开关与备份周期限制
    void onManualBackupClicked();

private:
    void setupUI();
    QWidget* createSettingsPanel();
    // 数值输入框点击时弹出数字键盘，输入结果由键盘直接写入对应输入框
    bool eventFilter(QObject* watched, QEvent* event);
    void openNumberKeypad(QLineEdit* target);

    // 调用系统API设置显示器亮度(0-100)，异步执行不阻塞UI
    void applyDisplayBrightness(int percent);
    /** 亮度调整平台分支与日志（applyDisplayBrightness拆解） */
    void writeBrightnessLog(int percent, const QString& method, const QString& result, int exitCode);
    void applyBrightnessWindows(int percent);
    void applyBrightnessLinux(int percent);
    // 执行数据库自动备份（保存设置时触发首次备份）
    void performDatabaseBackup();
    /**
     * @brief 启动一次 mysqldump 导出，异步执行不阻塞界面
     * @param backupPath 备份文件存放目录（不存在时自动创建）
     * @param onFinished 完成回调：参数1=true 表示导出成功；
     *                    参数2 成功时为备份文件完整路径，失败时为失败原因说明
     */
    void startMysqlDumpBackup(const QString& backupPath,
                              const std::function<void(bool, const QString&)>& onFinished);

    // 顶部工具栏按钮
    QPushButton* m_saveAllBtn = nullptr;

    // 数值输入框（只读，点击弹数字键盘）
    QLineEdit* m_overdueEdit = nullptr;       // 逾期告警阈值（小时）
    QLineEdit* m_idleLogoutEdit = nullptr;    // 无操作自动退出时长（分钟）
    QLineEdit* m_brightnessEdit = nullptr;    // 屏幕亮度百分比
    QLineEdit* m_backupPeriodEdit = nullptr;  // 备份周期（天）

    // 备份设置
    QCheckBox* m_autoBackupCheck = nullptr;
    QPushButton* m_manualBackupBtn = nullptr;  // 手动备份按钮（立即导出一次数据库）
    QLineEdit* m_backupPathEdit = nullptr;
    NumKeypad* m_numKeypad = nullptr;          // 数值输入共用的数字键盘
    bool    m_backingUp = false;       // 防止保存触发并发启动多个 mysqldump

    // 离开页面未保存时提示用户
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void snapshotSettings();      // 快照当前UI值
    bool isDirty();  // 检测UI值是否与快照不同
    void loadConfigFromIni();  // 从本地INI文件加载配置到UI
    bool saveConfigToIni();  // 将当前UI值写入本地INI文件，返回是否成功

    // ── 设置快照（进入页面时备份，未保存离开时还原）──
    struct SettingsSnapshot {
        int overdueHours = 0, idleLogoutMinutes = 0, brightness = 0;
        bool autoBackup = false;
        int backupPeriodDays = 0;
        QString backupPath;
    } m_snapshot;
};
