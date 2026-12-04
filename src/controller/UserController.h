/**
 * @file UserController.h
 * @brief 用户管理控制层：用户新增/编辑与口令维护
 * @author 袁燕
 */
#pragma once
#include <QObject>
#include "model/User.h"
#include "db/UserDAO.h"
#include "db/RecordDAO.h"

// 分层定位：Controller 负责用户读查询与密码/状态等管理动作；
// 人脸特征比对与登录鉴权走 services/FaceRecognitionService 与 AuthService。
class UserController : public QObject {
    Q_OBJECT
public:
    explicit UserController(QObject* parent = nullptr);

    struct PageResult { QList<User> list; int total = 0; int page = 1; int pageSize = 20; };

    /// 分页查询用户列表
    /// @param excludeHidden true=排除内置维护账号（用户管理列表用），false=包含（登录下拉用）
    PageResult  getUserList(int page, int pageSize, const QString& keyword = "",
                            const QString& status = "", const QString& role = "",
                            bool excludeHidden = false);
    User        getUserById(int userId);
    /// 判断姓名是否已被其他未注销账户占用（禁用账户同样占用）
    /// @param name 待检查的姓名
    /// @param excludeUserId 编辑场景排除自身（大于0时生效）
    /// @return true=已存在同名账户
    bool        isNameExists(const QString& name, int excludeUserId = 0);
    int         createUser(const User& user, const QString& password);
    bool        updateUser(const User& user);
    bool        changePassword(int userId, const QString& oldPwd, const QString& newPwd);
    /// 首次登录强制改密：初始口令是公开默认值，校验原口令无意义，故不校验原口令
    bool        forceChangePassword(int userId, const QString& newPwd);
    bool        resetPassword(int userId, const QString& newPwd, bool mustChange = true);
    /// 判断用户是否仍有未归还工具（人员管理列表置灰删除按钮用）
    bool        hasActiveBorrows(int userId);
    /**
     * @brief 删除用户（软删除）：无未归还工具时置为 deleted 并清空人脸特征
     * @param userId 用户ID
     * @param reason 非空时回写删除被拒原因（存在未归还工具）
     * @return true=删除成功；false=存在未归还工具或写库失败
     */
    bool        deleteUser(int userId, QString* reason = nullptr);

signals:
    void userCreated(int userId);
    void userUpdated(int userId);

private:
    db::UserDAO m_dao;
    db::RecordDAO m_recordDao;  // 删除前置校验：未归还借用记录

    bool validateRealName(const QString& name, int excludeUserId = 0);
    bool validatePassword(const QString& password, QString& errorMsg);
};
