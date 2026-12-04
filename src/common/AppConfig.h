/**
 * @file AppConfig.h
 * @brief 本地 INI 配置读写：数据库连接参数、机组、网络与借还参数的唯一来源
 * @author 袁燕
 */
#pragma once
#include <QString>
#include <QSettings>
#include <QMutex>
#include <QDate>

class AppConfig {
public:
    /// 默认构造：读写程序目录下的 system.ini
    /// 生产代码统一用 instance()；放开构造权限是为了让测试能构造独立实例。
    AppConfig();
    /// 指定INI路径构造：供测试使用独立配置，避免多实例争抢或污染生产 system.ini
    explicit AppConfig(const QString& iniPath);
    ~AppConfig();

    static AppConfig& instance();

    // ═══════════════════════════════════════════════
    // 数据库配置
    // ═══════════════════════════════════════════════
    QString dbHost() const;
    int     dbPort() const;
    QString dbName() const;
    QString dbUser() const;
    QString dbPass() const;


    // ═══════════════════════════════════════════════
    // 本机机组信息
    // ═══════════════════════════════════════════════
    int     localMachineGroupId() const;

    // ═══════════════════════════════════════════════
    // 告警配置（Alert节）
    // ═══════════════════════════════════════════════
    int  alertOverdueHours() const;     // 逾期告警阈值(小时)
    void setAlertOverdueHours(int v);

    // ═══════════════════════════════════════════════
    // 借还配置（Borrow节）
    // ═══════════════════════════════════════════════
    int  borrowMaxCount() const;        // 最大借用数
    int  borrowDefaultPeriod() const;   // 默认借用期限(小时)
    void setBorrowDefaultPeriod(int v);
    int  borrowReturnBuffer() const;    // 归还缓冲时间(分钟)
    void setBorrowReturnBuffer(int v);
    int  borrowBrightness() const;      // 屏幕亮度(%)
    void setBorrowBrightness(int v);

    // ═══════════════════════════════════════════════
    // 备份配置（Backup节）
    // ═══════════════════════════════════════════════
    bool    backupAutoEnabled() const;
    void    setBackupAutoEnabled(bool v);
    int     backupPeriod() const;       // 0=每日, 1=每周一, 2=每周日（与UI按钮文字一致）
    void    setBackupPeriod(int v);
    QString backupPath() const;
    void    setBackupPath(const QString& v);
    QDate   lastBackupDate() const;       // 上次成功备份日期（自动备份按周期去重用，空=从未备份）
    void    setLastBackupDate(const QDate& d);

    // ═══════════════════════════════════════════════
    // UI 缩放配置（UI节）：>0 时覆盖自动设备识别的等比缩放
    // 与 DeviceProfile 共用 [UI] uiScale 同一键，语义一致
    // ═══════════════════════════════════════════════

    // ═══════════════════════════════════════════════
    // 通用读写 + 持久化
    // ═══════════════════════════════════════════════
    QString value(const QString& key, const QString& defaultValue = "") const;
    void    setValue(const QString& key, const QString& value);
    void    save();   // 同步写入INI文件
    void    load();   // 从INI文件加载
    QString iniFilePath() const;  // 返回INI文件路径

    // ═══════════════════════════════════════════════
    // 系统配置（System节）
    // ═══════════════════════════════════════════════
    QString appVersion() const;        // 应用版本号（从INI的System/version读取，默认SC::APP_VERSION）
    int  idleLogoutMinutes() const;    ///< 无操作自动退出时长（分钟，1~60，越界取默认值）
    void setIdleLogoutMinutes(int v);  ///< 写入无操作自动退出时长（分钟，越界写默认值）


private:
    AppConfig(const AppConfig&) = delete;
    AppConfig& operator=(const AppConfig&) = delete;

    /// 按指定路径初始化：不存在时创建默认INI，随后加载到内存
    void initFromIniFile(const QString& path);
    // 首次运行时创建默认INI文件（与执行文件同级）
    void createDefaultIni(const QString& path);

    QSettings* m_settings = nullptr;
    QString    m_iniPath;
    QString    m_host, m_name, m_user, m_pass;
    int        m_port = 3306;
    int        m_localGroupId = 0;
    QString    m_localGroupName;
    mutable QMutex m_mutex;
};
