/**
 * @file UserInputValidator.h
 * @brief 用户输入校验规则与提示文案的唯一来源 — 纯字符串处理，无UI依赖，可供页面层共享
 * @author 袁燕
 *
 * 登录页、忘记密码、首次登录强制改密、用户管理四处都要校验"姓名"和"密码"，
 * 规则与提示文案集中在此，避免同一规则在多处各写一遍而产生措辞不一致。
 */
#pragma once

#include <QString>
#include <QRegularExpression>
#include "common/Constants.h"

namespace common {

/// 判断姓名输入格式是否合法
/// @param name 待校验的姓名文本（调用方应先 trim）
/// @return true=格式合法：2-32位中文、字母、数字或间隔号
inline bool isValidName(const QString& name)
{
    static const QRegularExpression namePattern(
        QStringLiteral("^[\\x{4e00}-\\x{9fa5}A-Za-z0-9\\x{b7}]{2,32}$"));
    return namePattern.match(name).hasMatch();
}

/// 姓名输入格式非法时的提示文案
/// @return 面向用户的简短提示
inline QString nameInvalidText()
{
    return QStringLiteral("姓名应为2-32位中文、字母、数字或间隔号");
}

/// 密码长度不足时的提示文案
/// @return 面向用户的简短提示，长度下限取自 SC::PASSWORD_MIN_LENGTH
inline QString passwordTooShortText()
{
    return QStringLiteral("密码长度至少%1位").arg(SC::PASSWORD_MIN_LENGTH);
}

/// 密码长度超长时的提示文案
/// @return 面向用户的简短提示，长度上限取自 SC::PASSWORD_MAX_LENGTH
inline QString passwordTooLongText()
{
    return QStringLiteral("密码长度不能超过%1位").arg(SC::PASSWORD_MAX_LENGTH);
}

/// 口令规则的一行式说明（供对话框顶部提示使用）
/// @return 面向用户的简短说明，含长度区间与"不能用初始密码"两条约束
inline QString passwordRuleText()
{
    return QStringLiteral("密码长度为%1-%2位，不能用%3")
        .arg(SC::PASSWORD_MIN_LENGTH)
        .arg(SC::PASSWORD_MAX_LENGTH)
        .arg(SC::DEFAULT_INIT_PASSWORD);
}

} // namespace common
