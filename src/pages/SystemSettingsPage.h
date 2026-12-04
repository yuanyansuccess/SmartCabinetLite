/**
 * @file SystemSettingsPage.h
 * @brief 系统设置页面 - 1:1复刻BS端SystemSettings.vue
 * @author 袁燕
 *
 * 实现系统设置页各项设置功能，与后台功能保持一致
 * 布局：三个分页（告警参数/借还设置/备份管理）
 * 顶部工具栏：保存全部设置按钮
 */
#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QLineEdit>
#include <QComboBox>
#include <QPushButton>
#include <QCheckBox>
#include <QLabel>
#include <QSlider>
#include <QSpinBox>
#include <functional>  // 备份完成回调（std::function）

class QVBoxLayout;
class QTableWidget;

#include <QList>
#include <QScrollArea>
#include <QStackedWidget>

class SystemSettingsPage : public QWidget {
    Q_OBJECT
public:
    explicit SystemSettingsPage(QWidget* parent = nullptr);
    void refresh();

private slots:
    void onSaveAll();
    void onSaveAlert();
    void onSaveBorrow();
    void onSaveBackup();
    // 手动备份：立即执行一次数据库导出，不受自动备份开关与备份周期限制
    void onManualBackupClicked();

private:
    void setupUI();
    void updateTabStyles();
    bool eventFilter(QObject* watched, QEvent* event);
    // QStackedWidget切换，去掉highlightPanel和滚动
    void switchTab(int index);
    // 更新按钮组样式（备份周期）
    void updateBackupPeriodBtnStyles();
    // 统一设置一组按钮的选中态样式（选中用主色，其余用默认色）
    void applyButtonGroupStyle(QPushButton* const* buttons, int count, int selectedIndex);

    // 创建三个面板
    QWidget* createAlertPanel();
    QWidget* createBorrowPanel();
    QWidget* createBackupPanel();
    void buildBackupForm(QVBoxLayout* layout);
    void buildBackupSaveBar(QVBoxLayout* layout);

    // 调用系统API设置显示器亮度(0-100)，异步执行不阻塞UI
    void applyDisplayBrightness(int percent);
    /** 亮度调整平台分支与日志（applyDisplayBrightness拆解） */
    void writeBrightnessLog(int percent, const QString& method, const QString& result, int exitCode);
    void applyBrightnessWindows(int percent);
    void applyBrightnessLinux(int percent);
    // 执行数据库自动备份（保存备份设置时触发首次备份；定时调度也复用此入口）
    void performDatabaseBackup();
    void initBackupScheduler();   // 启动自动备份定时器（每小时轮询一次）
    void onBackupTimerTick();     // 定时器超时：按周期判断今天是否应备份
    /**
     * @brief 启动一次 mysqldump 导出，异步执行不阻塞界面
     * @param backupPath 备份文件存放目录（不存在时自动创建）
     * @param onFinished 完成回调：参数1=true 表示导出成功；
     *                    参数2 成功时为备份文件完整路径，失败时为失败原因说明
     */
    void startMysqlDumpBackup(const QString& backupPath,
                              const std::function<void(bool, const QString&)>& onFinished);
    // 选项卡
    int m_activeTabIndex = 0;
    QList<QLabel*> m_tabLabels;
    QStackedWidget* m_stackedWidget = nullptr;  // 替代QScrollArea
    // 面板引用
    QWidget* m_backupPanel = nullptr;

    // 顶部工具栏按钮
    QPushButton* m_saveAllBtn = nullptr;

    // 告警参数
    QSpinBox* m_overdueSpin = nullptr;       // 逾期告警阈值（小时）
    QSpinBox* m_idleLogoutSpin = nullptr;  // 无操作自动退出时长（分钟）

    // 借还设置
    QSpinBox* m_defaultPeriodSpin = nullptr;
    QSpinBox* m_returnBufferSpin = nullptr;
    QSlider* m_brightnessSlider = nullptr;
    QLabel* m_brightnessValueLabel = nullptr;

    // 备份管理
    QCheckBox* m_autoBackupCheck = nullptr;
    QPushButton* m_manualBackupBtn = nullptr;  // 手动备份按钮（立即导出一次数据库）
    // 备份周期为按钮组
    QPushButton* m_backupBtn1 = nullptr;
    QPushButton* m_backupBtn2 = nullptr;
    QPushButton* m_backupBtn3 = nullptr;
    int m_backupPeriod = 0;  // 0=每日, 1=每周一, 2=每周日
    QLineEdit* m_backupPathEdit = nullptr;
    QTimer* m_backupTimer = nullptr;   // 自动备份调度定时器（SystemSettingsPage 常驻，随程序生命周期运行）
    bool    m_backingUp = false;       // 防止自动/保存触发并发启动多个 mysqldump

    // 离开页面未保存时提示用户
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void snapshotSettings();      // 快照当前UI值
    bool isDirty();  // 检测UI值是否与快照不同
    void loadConfigFromIni();  // 从本地INI文件加载配置到UI
    bool saveConfigToIni();  // 将当前UI值写入本地INI文件，返回是否成功

    // ── 设置快照（进入页面时备份，未保存离开时还原）──
    // 基础类型一律给初值：快照若带着随机值，还原时会把随机值写回界面
    struct SettingsSnapshot {
        // 告警参数
        int overdueHours = 0, idleLogoutMinutes = 0;
        // 借还设置
        int defaultPeriod = 0, returnBuffer = 0, brightness = 0;
        // 备份管理
        bool autoBackup = false;
        int backupPeriod = 0;
        QString backupPath;
    } m_snapshot;
};
