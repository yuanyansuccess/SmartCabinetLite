/**
 * @file AppConfig.cpp
 * @brief 本地 INI 配置读写：默认值创建、读取与持久化
 * @author 袁燕
 */
#include "AppConfig.h"
#include "Constants.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QTextStream>

/**
 * @brief 获取全局配置实例
 * @return 进程内唯一的配置实例
 * @note 首次调用时创建，指向程序目录下的 system.ini
 */
AppConfig& AppConfig::instance() {
    static AppConfig inst;
    return inst;
}

// 生产路径：ini 文件与执行文件同级，文件名 system.ini
AppConfig::AppConfig()
    : AppConfig(QCoreApplication::applicationDirPath() + "/system.ini")
{
}

// 指定路径构造：测试可传入独立 ini，避免与生产 system.ini 互相干扰
AppConfig::AppConfig(const QString& iniPath)
    : m_settings(nullptr)
    , m_host(SC::DB_HOST), m_port(SC::DB_PORT)
    , m_name(SC::DB_NAME), m_user(SC::DB_USER), m_pass(SC::DB_PASS)
    , m_localGroupId(0)
{
    initFromIniFile(iniPath);
}

/**
         * @brief 按指定路径初始化配置文件
         * @param path INI 文件路径
         */
void AppConfig::initFromIniFile(const QString& path) {
    m_iniPath = path;
    // 首次运行时创建默认INI文件，写入软件版本等默认值
    if (!QFile::exists(m_iniPath)) {
        createDefaultIni(m_iniPath);
    }
    m_settings = new QSettings(m_iniPath, QSettings::IniFormat);
    m_settings->setFallbacksEnabled(false);
    load();
}

AppConfig::~AppConfig() { delete m_settings; }

/**
         * @brief 读取当前配置文件路径
         * @return INI 文件路径
         */
QString AppConfig::iniFilePath() const { return m_iniPath; }


/**
 * @brief 首次运行时创建默认 INI 文件（与可执行文件同级）
 * @details 写入软件版本号与各配置节默认值，确保用户可手动编辑；
 *          直接写 UTF-8 字节流（Qt6 不再提供 QTextStream::setCodec，需自行保证编码）
 * @param path 要创建的 INI 文件完整路径
 */
void AppConfig::createDefaultIni(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        qWarning() << "[AppConfig] 无法创建默认INI文件:" << path;
        return;
    }
    // 用QString拼接INI内容，统一toUtf8写入，避免C++字面量指针相加编译错误
    QString content;
    content += "[System]\n";
    content += "version=" + SC::APP_VERSION + "\n";
    content += "idle_logout_minutes=" + QString::number(SC::IDLE_LOGOUT_MINUTES) + "\n";
    content += "\n";
    content += "[Database]\n";
    content += "host=" + SC::DB_HOST + "\n";
    content += "port=" + QString::number(SC::DB_PORT) + "\n";
    content += "name=" + SC::DB_NAME + "\n";
    content += "user=" + SC::DB_USER + "\n";
    content += "pass=" + SC::DB_PASS + "\n";
    content += "\n";
    content += "[Local]\n";
    content += "group_id=1\n";
    content += "group_name=发动机维护机组\n";
    content += "\n";
    content += "[Alert]\n";
    content += "overdue_hours=" + QString::number(SC::ALERT_OVERDUE_HOURS) + "\n";
    content += "\n";
    content += "[Borrow]\n";
    content += "max_count=" + QString::number(SC::BORROW_MAX_COUNT) + "\n";
    content += "default_period=" + QString::number(SC::BORROW_DEFAULT_PERIOD) + "\n";
    content += "return_buffer=" + QString::number(SC::BORROW_RETURN_BUFFER) + "\n";
    content += "manual_unlock=" + QString(SC::BORROW_MANUAL_UNLOCK ? "true" : "false") + "\n";
    content += "brightness=" + QString::number(SC::BORROW_BRIGHTNESS) + "\n";
    content += "face_sensitivity=" + QString::number(SC::BORROW_FACE_SENSITIVITY) + "\n";
    content += "\n";
    content += "[Backup]\n";
    content += "auto_enabled=" + QString(SC::BACKUP_AUTO_ENABLED ? "true" : "false") + "\n";
    content += "period_days=" + QString::number(SC::BACKUP_PERIOD) + "\n";
    content += "path=" + SC::defaultBackupPath() + "\n";
    content += "last_backup_date=\n";  // 上次成功备份日期，空=从未备份（自动备份按周期去重用）

    // UTF-8 BOM (QSettings IniFormat识别BOM确保中文不乱码)
    file.write("\xEF\xBB\xBF");
    file.write(content.toUtf8());
    file.close();
    qInfo() << "[AppConfig] 已创建默认INI文件:" << path;
}



// ═══════════════════════════════════════════════
// 数据库配置
// ═══════════════════════════════════════════════
/**
 * @brief 读取数据库主机地址
 * @return 数据库主机地址（IP 或域名）
 */
QString AppConfig::dbHost() const { QMutexLocker l(&m_mutex); return m_host; }
/**
 * @brief 读取数据库端口
 * @return 数据库端口号
 */
int     AppConfig::dbPort() const { QMutexLocker l(&m_mutex); return m_port; }
/**
 * @brief 读取数据库名
 * @return 数据库名称
 */
QString AppConfig::dbName() const { QMutexLocker l(&m_mutex); return m_name; }
/**
 * @brief 读取数据库账号
 * @return 数据库登录账号
 */
QString AppConfig::dbUser() const { QMutexLocker l(&m_mutex); return m_user; }
/**
 * @brief 读取数据库口令
 * @return 数据库登录口令
 */
QString AppConfig::dbPass() const { QMutexLocker l(&m_mutex); return m_pass; }

// ═══════════════════════════════════════════════
// 系统配置（System节）
// ═══════════════════════════════════════════════
/**
 * @brief 读取应用版本号
 * @return 版本号文本，默认取 SC::APP_VERSION
 */
QString AppConfig::appVersion() const {
    QMutexLocker l(&m_mutex);
    return m_settings->value("System/version", SC::APP_VERSION).toString();
}

/**
 * @brief 读取无操作自动退出时长
 * @return 分钟数；配置缺失或超出 1~60 时返回默认时长
 */
int AppConfig::idleLogoutMinutes() const {
    QMutexLocker l(&m_mutex);
    const int minutes = m_settings->value("System/idle_logout_minutes", SC::IDLE_LOGOUT_MINUTES).toInt();
    if (minutes < SC::IDLE_LOGOUT_MIN_MINUTES || minutes > SC::IDLE_LOGOUT_MAX_MINUTES) {
        return SC::IDLE_LOGOUT_MINUTES;
    }
    return minutes;
}

/**
 * @brief 写入无操作自动退出时长
 * @param v 分钟数；超出 1~60 时写入默认时长
 */
void AppConfig::setIdleLogoutMinutes(int v) {
    QMutexLocker l(&m_mutex);
    const int minutes = (v >= SC::IDLE_LOGOUT_MIN_MINUTES && v <= SC::IDLE_LOGOUT_MAX_MINUTES)
                        ? v : SC::IDLE_LOGOUT_MINUTES;
    m_settings->setValue("System/idle_logout_minutes", minutes);
}



/**
         * @brief 写入数据库连接配置
         * @param host 地址
         * @param port 端口
         * @param name 数据库名
         * @param user 账号
         * @param pass 口令
         */

// ═══════════════════════════════════════════════
// 本机机组
// ═══════════════════════════════════════════════
/**
 * @brief 读取本机组ID
 * @return 本机组ID；未配置时返回 0
 */
int AppConfig::localMachineGroupId() const {
    QMutexLocker l(&m_mutex); return m_localGroupId;
}
/**
 * @brief 读取本机组名称
 */

// ═══════════════════════════════════════════════
// 告警配置
// ═══════════════════════════════════════════════
int AppConfig::alertOverdueHours() const { QMutexLocker l(&m_mutex); return m_settings->value("Alert/overdue_hours",     SC::ALERT_OVERDUE_HOURS).toInt(); }
/**
 * @brief 设置逾期告警阈值（小时）
 * @param v 逾期阈值，单位小时
 */
void AppConfig::setAlertOverdueHours(int v)       { QMutexLocker l(&m_mutex); m_settings->setValue("Alert/overdue_hours", v); }

// ═══════════════════════════════════════════════
// 借还配置
// ═══════════════════════════════════════════════
int AppConfig::borrowMaxCount() const       { QMutexLocker l(&m_mutex); return m_settings->value("Borrow/max_count",         SC::BORROW_MAX_COUNT).toInt(); }
int AppConfig::borrowDefaultPeriod() const  { QMutexLocker l(&m_mutex); return m_settings->value("Borrow/default_period",    SC::BORROW_DEFAULT_PERIOD).toInt(); }
/**
 * @brief 设置借用默认周期
 * @param v 默认借用周期（天）
 */
void AppConfig::setBorrowDefaultPeriod(int v)         { QMutexLocker l(&m_mutex); m_settings->setValue("Borrow/default_period", v); }
int AppConfig::borrowReturnBuffer() const   { QMutexLocker l(&m_mutex); return m_settings->value("Borrow/return_buffer",     SC::BORROW_RETURN_BUFFER).toInt(); }
/**
 * @brief 设置归还缓冲时间（分钟）
 * @param v 归还缓冲时间，单位分钟
 */
void AppConfig::setBorrowReturnBuffer(int v)          { QMutexLocker l(&m_mutex); m_settings->setValue("Borrow/return_buffer", v); }

/**
 * @brief 设置是否允许手动开锁
 */

/**
 * @brief 读取屏幕亮度百分比，越界时回退默认值
 * @return 亮度百分比，范围 30~100
 */
int AppConfig::borrowBrightness() const {
    QMutexLocker l(&m_mutex);
    const int value = m_settings->value("Borrow/brightness", SC::BORROW_BRIGHTNESS).toInt();
    return qBound(SC::BRIGHTNESS_MIN_PERCENT, value, SC::BRIGHTNESS_MAX_PERCENT);
}
/**
 * @brief 设置屏幕亮度
 * @param v 亮度百分比，钳制到 30~100
 */
void AppConfig::setBorrowBrightness(int v) {
    QMutexLocker l(&m_mutex);
    m_settings->setValue("Borrow/brightness", qBound(SC::BRIGHTNESS_MIN_PERCENT, v, SC::BRIGHTNESS_MAX_PERCENT));
}

// ═══════════════════════════════════════════════
// 备份配置
// ═══════════════════════════════════════════════
bool AppConfig::backupAutoEnabled() const  { QMutexLocker l(&m_mutex); return m_settings->value("Backup/auto_enabled", SC::BACKUP_AUTO_ENABLED).toBool(); }
/**
 * @brief 设置是否自动备份
 * @param v true 启用定时自动备份，false 关闭
 */
void AppConfig::setBackupAutoEnabled(bool v)       { QMutexLocker l(&m_mutex); m_settings->setValue("Backup/auto_enabled", v); }
/**
 * @brief 读取自动备份周期（天）
 * @return 距上次备份的天数；新键 period_days 优先，旧配置按旧语义折算
 */
int AppConfig::backupPeriod() const {
    QMutexLocker l(&m_mutex);
    if (m_settings->contains("Backup/period_days")) {
        const int days = m_settings->value("Backup/period_days").toInt();
        return qBound(SC::BACKUP_PERIOD_MIN_DAYS, days, SC::BACKUP_PERIOD_MAX_DAYS);
    }
    // 未升级的旧配置只有三种取值：0 按每天处理，其余按每 7 天处理
    const int legacy = m_settings->value("Backup/period", SC::BACKUP_PERIOD).toInt();
    return legacy == 0 ? 1 : 7;
}
/**
 * @brief 设置自动备份周期（天）
 * @param v 距上次备份的天数，钳制到 1~365
 */
void AppConfig::setBackupPeriod(int v) {
    QMutexLocker l(&m_mutex);
    m_settings->setValue("Backup/period_days",
                         qBound(SC::BACKUP_PERIOD_MIN_DAYS, v, SC::BACKUP_PERIOD_MAX_DAYS));
}
QString AppConfig::backupPath() const      { QMutexLocker l(&m_mutex); return m_settings->value("Backup/path",         SC::defaultBackupPath()).toString(); }

/**
 * @brief 读取上次执行数据库备份的日期，用来保证同一天不重复备份
 * @return 上次备份的日期；从没备份过时返回无效日期
 */
QDate AppConfig::lastBackupDate() const {
    QMutexLocker l(&m_mutex);
    QString stored = m_settings->value("Backup/last_backup_date", "").toString().trimmed();
    return stored.isEmpty() ? QDate() : QDate::fromString(stored, SC::DATE_FORMAT);
}

/**
 * @brief 记下本次备份的日期，写进配置文件供下次启动比对
 * @param d 本次备份日期
 */
void AppConfig::setLastBackupDate(const QDate& d) {
    QMutexLocker l(&m_mutex);
    m_settings->setValue("Backup/last_backup_date", d.toString(SC::DATE_FORMAT));
}
/**
 * @brief 设置备份路径
 * @param v 备份文件存放目录路径
 */
void AppConfig::setBackupPath(const QString& v)    { QMutexLocker l(&m_mutex); m_settings->setValue("Backup/path", v); }

// ═══════════════════════════════════════════════
// 通用读写
// ═══════════════════════════════════════════════
/**
         * @brief 读取配置项
         * @param key 配置键
         * @param defaultValue 键不存在时返回的默认值
         * @return 配置值
         */
QString AppConfig::value(const QString& key, const QString& defaultValue) const {
    QMutexLocker l(&m_mutex);
    return m_settings->value(key, defaultValue).toString();
}

/**
 * @brief 写入配置项到内存（需调用 save 落盘）
 * @param key 配置键名
 * @param value 要写入的配置值（与 key 对应）
 */
void AppConfig::setValue(const QString& key, const QString& value) {
    QMutexLocker l(&m_mutex);
    m_settings->setValue(key, value);
}

// ═══════════════════════════════════════════════
// 持久化：从INI文件加载 / 同步写入
// ═══════════════════════════════════════════════
/**
         * @brief 将内存中的配置写入 INI 文件
         */
void AppConfig::save() {
    QMutexLocker l(&m_mutex);
    m_settings->setValue("Database/host", m_host);
    m_settings->setValue("Database/port", m_port);
    m_settings->setValue("Database/name", m_name);
    m_settings->setValue("Database/user", m_user);
    m_settings->setValue("Database/pass", m_pass);
    m_settings->setValue("Local/group_id",   m_localGroupId);
    m_settings->setValue("Local/group_name", m_localGroupName);
    m_settings->sync();
}

/**
         * @brief 从 INI 文件重新加载配置到内存
         */
void AppConfig::load() {
    QMutexLocker l(&m_mutex);
    m_host = m_settings->value("Database/host", SC::DB_HOST).toString();
    m_port = m_settings->value("Database/port", SC::DB_PORT).toInt();
    m_name = m_settings->value("Database/name", SC::DB_NAME).toString();
    m_user = m_settings->value("Database/user", SC::DB_USER).toString();
    m_pass = m_settings->value("Database/pass", SC::DB_PASS).toString();
    m_localGroupId  = m_settings->value("Local/group_id",   1).toInt();
    m_localGroupName = m_settings->value("Local/group_name", QStringLiteral("发动机维护机组")).toString();
}
