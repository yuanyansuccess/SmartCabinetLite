/**
 * @file UserDAO.cpp
 * @brief 用户数据访问对象实现 — QJsonObject API + 实体类API，全部参数化查询
 * @author 袁燕
 */
#include "UserDAO.h"
#include "DatabaseManager.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QSqlRecord>
#include <QDateTime>
#include <QDebug>
#include "common/Constants.h"

namespace db {

namespace {
// 用户主信息的公共列清单：按账号查、按用户ID查、按姓名查、按实体查多处共用，
// 改字段时只改这一处，避免漏改一处造成字段错位。
const QString USER_SELECT =
    QStringLiteral("SELECT u.user_id, u.username, u.password_hash, u.password_salt, u.real_name, "
                   "u.role, u.must_change_pwd, u.face_feature, u.status, "
                   "u.last_login_at, u.created_at, u.updated_at "
                   "FROM sys_user u ");

/**
 * @brief 把用户查询的一行组装成结果对象
 * @param query 已执行到当前行的查询，取值列与 USER_SELECT 的列一致
 * @return 含用户各字段（userId/username/realName 等）的对象
 */
QJsonObject userJsonFromQuery(const QSqlQuery& query)
{
    QJsonObject user;
    user["userId"]        = query.value("user_id").toInt();
    user["username"]      = query.value("username").toString();
    user["passwordHash"]  = query.value("password_hash").toString();
    user["passwordSalt"]  = query.value("password_salt").toString();
    user["realName"]      = query.value("real_name").toString();
    user["role"]          = query.value("role").toString();
    user["mustChangePwd"] = query.value("must_change_pwd").toInt();
    user["faceFeature"]   = query.value("face_feature").toString();
    user["status"]        = query.value("status").toString();
    user["lastLoginAt"]   = query.value("last_login_at").toString();
    user["createdAt"]     = query.value("created_at").toString();
    user["updatedAt"]     = query.value("updated_at").toString();
    return user;
}
}

/**
 * @brief 查询结果行转换为用户实体
 * @param q 已定位到有效行的查询结果
 * @return 填充完成的用户实体
 */
User UserDAO::fromQuery(const QSqlQuery& q) {
    User u;
    u.userId       = q.value("user_id").toInt();
    u.username     = q.value("username").toString();
    u.passwordHash = q.value("password_hash").toString();
    u.passwordSalt = q.value("password_salt").toString();
    u.realName     = q.value("real_name").toString();
    u.role         = q.value("role").toString();
    u.mustChangePwd = q.value("must_change_pwd").toInt();
    u.faceFeature  = q.value("face_feature").toString();
    u.status       = q.value("status").toString();
    u.lastLoginAt  = q.value("last_login_at").toDateTime();
    u.createdAt    = q.value("created_at").toDateTime();
    u.updatedAt    = q.value("updated_at").toDateTime();
    return u;
}

/**
 * @brief 按登录账号查询用户
 * @param username 登录账号
 * @return 用户信息对象；账号不存在时返回空对象
 */
QJsonObject UserDAO::findByUsername(const QString& username) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    query.prepare(QString(USER_SELECT)
                  + "WHERE u.username = :username AND u.status != 'deleted'");
    query.bindValue(":username", username);
    if (!safeExec(query) || !query.next()) return QJsonObject();
    return userJsonFromQuery(query);
}

/**
 * @brief 按用户ID查询用户
 * @param userId 用户ID
 * @return 用户信息对象；不存在时返回空对象
 */
QJsonObject UserDAO::findById(int userId) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    query.prepare(QString(USER_SELECT)
                  + "WHERE u.user_id = :id AND u.status != 'deleted'");
    query.bindValue(":id", userId);
    if (!safeExec(query) || !query.next()) return QJsonObject();
    return userJsonFromQuery(query);
}

/**
 * @brief 按姓名查询用户（姓名查重：注销账户不算重名，禁用账户算重名）
 * @param name 待查询的姓名
 * @param excludeUserId 编辑场景排除自身，大于0时生效
 * @return 命中的用户对象；无匹配时返回空对象
 */
QJsonObject UserDAO::findUserByRealName(const QString& name, int excludeUserId) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    QString sql = QString(USER_SELECT)
                  + "WHERE u.real_name = :name AND u.status != 'deleted'";
    if (excludeUserId > 0) sql += QStringLiteral(" AND u.user_id != :excludeId");
    query.prepare(sql);
    query.bindValue(":name", name);
    if (excludeUserId > 0) query.bindValue(":excludeId", excludeUserId);
    if (!safeExec(query) || !query.next()) return QJsonObject();
    return userJsonFromQuery(query);
}

/**
 * @brief 更新用户人脸特征
 * @param userId 用户ID
 * @param feature 人脸特征串（512维向量的逗号分隔文本）
 * @return true=写入成功
 */
bool UserDAO::updateFace(int userId, const QString& feature) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    query.prepare("UPDATE sys_user SET face_feature = :f WHERE user_id = :id");
    query.bindValue(":f", feature); query.bindValue(":id", userId);
    return safeExec(query);
}

/**
 * @brief 清除用户人脸特征
 * @param userId 用户ID
 * @return true=清除成功
 */
bool UserDAO::deleteFace(int userId) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    query.prepare("UPDATE sys_user SET face_feature = NULL WHERE user_id = :id");
    query.bindValue(":id", userId);
    return safeExec(query);
}

/**
 * @brief 查询全部已录入人脸特征的用户（内置维护账号不参与人脸登录）
 * @param activeOnly true=仅启用账户（登录匹配用）；false=全部未注销账户（录入查重用）
 * @return 元素含 userId、username、realName、faceFeature 的数组；无人脸数据时返回空数组
 */
QJsonArray UserDAO::getAllFaceFeatures(bool activeOnly) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    // activeOnly=true：仅启用账户（登录匹配用，禁用账户由登录流程的状态检查单独拦截）；
    // false：全部未注销账户（人脸录入查重用，禁用账户的人脸同样参与通盘比对）
    QString sql = "SELECT u.user_id, u.username, u.real_name, u.face_feature "
                  "FROM sys_user u "
                  "WHERE u.face_feature IS NOT NULL AND u.face_feature != '' "
                  "AND u.username != :hiddenAdmin";
    sql += activeOnly ? " AND u.status = :st" : " AND u.status != :st";
    query.prepare(sql);
    query.bindValue(":hiddenAdmin", SC::HIDDEN_ADMIN_USERNAME);
    query.bindValue(":st", activeOnly ? SC::USER_ACTIVE : SC::USER_DELETED);
    safeExec(query);
    QJsonArray arr;
    while (query.next()) {
        QJsonObject item;
        item["userId"] = query.value("user_id").toInt();
        item["username"] = query.value("username").toString();
        item["realName"] = query.value("real_name").toString();
        item["faceFeature"] = query.value("face_feature").toString();
        arr.append(item);
    }
    return arr;
}

/**
 * @brief 记录用户登录成功（刷新最近登录时间）
 * @param userId 用户ID
 * @return true=记录成功
 */
bool UserDAO::recordLoginSuccess(int userId) {
    QSqlDatabase db = getDb();
    QSqlQuery query(db);
    query.prepare("UPDATE sys_user SET last_login_at = :now WHERE user_id = :id");
    query.bindValue(":now", QDateTime::currentDateTime().toString(Qt::ISODate));
    query.bindValue(":id", userId);
    return safeExec(query);
}

/**
 * @brief 按用户ID查询用户实体
 * @param userId 用户ID
 * @return 用户实体；不存在时返回默认构造的空实体
 */
User UserDAO::findUserById(int userId) {
    QSqlQuery q = query(USER_SELECT + "WHERE u.user_id = ?", {userId});
    if (q.next()) return fromQuery(q);
    return User();
}

/**
 * @brief 分页查询用户实体列表
 * @param page 页码，从1开始
 * @param pageSize 每页条数
 * @param keyword 关键字，为空不过滤
 * @param status 状态，为空不过滤
 * @param role 角色，为空不过滤
 * @param excludeHidden true=排除内置维护账号（用户管理列表用），false=包含（登录下拉用）
 * @return 管理员优先、其次按创建时间倒序的用户实体列表
 */
QList<User> UserDAO::findAllUsers(int page, int pageSize, const QString& keyword,
                                   const QString& status, const QString& role,
                                   bool excludeHidden) {
    // 列表与统计口径一致：注销账户不出现在用户列表
    QString sql = "SELECT u.* FROM sys_user u WHERE u.status != ?";
    QVariantList params;
    params << SC::USER_DELETED;
    if (excludeHidden) {
        sql += " AND u.username != ?";
        params << SC::HIDDEN_ADMIN_USERNAME;
    }
    if (!keyword.isEmpty()) {
        sql += " AND (u.real_name LIKE ? OR u.username LIKE ?)";
        QString kw = "%" + keyword + "%";
        params << kw << kw;
    }
    if (!status.isEmpty())  { sql += " AND u.status = ?";      params << status; }
    if (!role.isEmpty())    { sql += " AND u.role = ?";        params << role; }

    // 排序：管理员优先，其次按创建时间倒序；角色字面量以常量注入，与角色口径单一来源
    QList<User> list;
    const QString orderBy = QStringLiteral("CASE WHEN u.role='%1' THEN 0 ELSE 1 END, u.created_at DESC")
                                .arg(SC::ROLE_ADMIN);
    QSqlQuery q = query(paginate(sql, page, pageSize, orderBy), params);
    while (q.next()) {
        list.append(fromQuery(q));
    }
    return list;
}

/**
 * @brief 统计符合条件的用户数量
 * @param keyword 关键字，为空不过滤
 * @param status 状态，为空不过滤
 * @param role 角色，为空不过滤
 * @param excludeHidden true=排除内置维护账号（用户管理列表用），false=包含（登录下拉用）
 * @return 用户数量；始终排除状态为 deleted 的用户
 */
int UserDAO::countUsers(const QString& keyword,
                         const QString& status, const QString& role,
                         bool excludeHidden) {
    // 直接执行 COUNT 查询，不用 BaseDAO::count() 包装，避免双重 COUNT 恒为 1
    QString sql = "SELECT COUNT(*) FROM sys_user u WHERE u.status != 'deleted'";
    QVariantList params;
    if (excludeHidden) {
        sql += " AND u.username != ?";
        params << SC::HIDDEN_ADMIN_USERNAME;
    }
    if (!keyword.isEmpty()) {
        sql += " AND (u.real_name LIKE ? OR u.username LIKE ?)";
        QString kw = "%" + keyword + "%";
        params << kw << kw;
    }
    if (!status.isEmpty()) { sql += " AND u.status = ?";      params << status; }
    if (!role.isEmpty())   { sql += " AND u.role = ?";        params << role; }
    // 直接执行scalar，不通过count()包装（避免双重COUNT导致始终返回1）
    return scalar(sql, params).toInt();
}

/**
 * @brief 新增用户实体
 * @param user 待写入的用户实体
 * @return 新记录的用户ID；写入失败返回 -1
 */
int UserDAO::insertUser(const User& user) {
    QString sql = "INSERT INTO sys_user (username, password_hash, password_salt, real_name, "
                  "role, must_change_pwd, face_feature, status) "
                  "VALUES (?,?,?,?,?,?,?,?)";
    return insertAndGetId(sql, {user.username, user.passwordHash, user.passwordSalt,
                          user.realName, user.role, user.mustChangePwd, user.faceFeature,
                          user.status});
}

/**
 * @brief 按实体更新用户信息（姓名即登录账号，同步更新 username 列）
 * @param user 含用户ID与待更新字段的实体
 * @return true=更新成功
 */
bool UserDAO::updateUser(const User& user) {
    QString sql = "UPDATE sys_user SET real_name=?, username=?, "
                  "role=?, status=? WHERE user_id=?";
    return execute(sql, {user.realName, user.realName,
                   user.role, user.status, user.userId});
}

/**
 * @brief 更新用户状态
 * @param userId 用户ID
 * @param status 目标状态，取 SC::USER_* 常量
 * @return true=更新成功
 */
bool UserDAO::updateUserStatus(int userId, const QString& status) {
    return execute("UPDATE sys_user SET status = ? WHERE user_id = ?", {status, userId});
}

/**
 * @brief 软删除用户：置状态为 deleted 并清空人脸特征，借用与操作历史保留
 * @param userId 用户ID
 * @return true=更新到一条未删除的用户记录；用户不存在或已删除返回 false
 */
bool UserDAO::deleteUserById(int userId) {
    QSqlQuery q = query("UPDATE sys_user SET status = ?, face_feature = NULL "
                        "WHERE user_id = ? AND status <> ?",
                        {SC::USER_DELETED, userId, SC::USER_DELETED});
    return q.numRowsAffected() > 0;
}

/**
 * @brief 更新用户人脸特征
 * @param userId 用户ID
 * @param feature 人脸特征串
 * @return true=更新成功
 */
bool UserDAO::updateFaceFeature(int userId, const QString& feature) {
    return execute("UPDATE sys_user SET face_feature = ? WHERE user_id = ?", {feature, userId});
}

/**
 * @brief 更新用户口令哈希与盐值，并清除强制改密标志
 * @param userId 用户ID
 * @param hash 口令哈希
 * @param salt 口令盐值
 * @return true=更新成功
 * @note 改密成功即视为用户已自设新口令，must_change_pwd 同步清 0，避免重复弹强制改密窗
 */
bool UserDAO::updateUserPassword(int userId, const QString& hash, const QString& salt) {
    // 位置占位符 ?：BaseDAO::execute 内部按 params 顺序做 bindValue(i)，
    // 只支持位置占位符；命名占位符需走 query()+手动 bindValue 路径
    return execute("UPDATE sys_user SET password_hash=?, password_salt=?, must_change_pwd=0 WHERE user_id=?",
                   {hash, salt, userId});
}

/**
 * @brief 设置强制改密标志（新建用户/管理员重置密码后置 1，用户改密成功后由改密方法清 0）
 * @param userId 用户ID
 * @param mustChange 1=下次登录必须修改初始密码；0=不强制
 * @return true=更新成功
 */
bool UserDAO::setMustChangePwd(int userId, int mustChange) {
    return execute("UPDATE sys_user SET must_change_pwd = ? WHERE user_id = ?", {mustChange, userId});
}

} // namespace db
