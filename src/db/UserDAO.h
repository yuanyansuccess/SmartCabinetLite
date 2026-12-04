/**
 * @file UserDAO.h
 * @brief 用户数据访问对象，提供用户记录的查询、新增、更新与人脸特征管理接口
 * @author 袁燕
 */
#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QSqlDatabase>
#include <QSqlQuery>
#include "model/User.h"
#include "BaseDAO.h"

namespace db {

class UserDAO : public BaseDAO {
public:
    UserDAO() = default;

    // ═══════════════════════════════════════════════
    // QJsonObject API（Service层使用）
    // ═══════════════════════════════════════════════
    QJsonObject  findByUsername(const QString& username);
    QJsonObject  findById(int userId);
    /// 按姓名查询用户（注销账户不参与重名判定）
    /// @param name 待查询的姓名
    /// @param excludeUserId 编辑场景排除自身（大于0时生效）
    /// @return 命中的用户对象；无匹配时返回空对象
    QJsonObject  findUserByRealName(const QString& name, int excludeUserId = 0);
    bool         updateFace(int userId, const QString& faceFeature);
    bool         deleteFace(int userId);
    /// 查询所有已录入人脸的用户（内置维护账号不参与人脸登录）
    /// @param activeOnly true=仅启用账户（登录匹配用）；false=全部未注销账户（录入查重用，
    ///                   禁用/待激活账户的人脸同样占用一张脸，防止账户重新启用后一张脸挂两户）
    /// @return 元素含 userId、username、realName、faceFeature 的数组；无人脸数据时返回空数组
    QJsonArray   getAllFaceFeatures(bool activeOnly = true);
    bool         recordLoginSuccess(int userId);

    // ═══════════════════════════════════════════════
    // 实体类API（Controller层使用）
    // ═══════════════════════════════════════════════
    User         findUserById(int userId);
    /// 分页查询用户实体列表
    /// @param page 页码（从1开始）；pageSize 每页条数；keyword 姓名/账号模糊匹配；status 状态；role 角色
    /// @param excludeHidden true=排除内置维护账号（用户管理列表用），false=包含（登录下拉用）
    /// @return 用户实体列表
    QList<User>  findAllUsers(int page = 1, int pageSize = 20, const QString& keyword = "",
                              const QString& status = "", const QString& role = "",
                              bool excludeHidden = false);
    /// 统计符合条件的用户数量（口径与 findAllUsers 一致）
    /// @return 用户数量；始终排除 deleted 状态
    int          countUsers(const QString& keyword = "",
                            const QString& status = "", const QString& role = "",
                            bool excludeHidden = false);
    int          insertUser(const User& user);
    bool         updateUser(const User& user);
    bool         updateUserStatus(int userId, const QString& status);
    /**
     * @brief 软删除用户：置状态为 deleted 并清空人脸特征，历史记录保留
     * @param userId 用户ID
     * @return true=更新到一条未删除的用户记录
     */
    bool         deleteUserById(int userId);
    bool         updateFaceFeature(int userId, const QString& feature);
    bool         updateUserPassword(int userId, const QString& hash, const QString& salt);
    bool         setMustChangePwd(int userId, int mustChange);  // 置/清强制改密标志（1=强制，0=不强制）

    static User fromQuery(const QSqlQuery& q);
};

} // namespace db
