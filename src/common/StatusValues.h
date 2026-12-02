/**
 * @file StatusValues.h
 * @brief 工具状态取值（状态字符串单一来源，供公共常量与状态展示层共用）
 * @author 袁燕
 */
#pragma once
#include <QString>

namespace SC {
// ── 工具状态 ──
const QString TOOL_IN_STOCK    = "in_stock";
const QString TOOL_BORROWED    = "borrowed";
const QString TOOL_MAINTENANCE = "maintenance";
const QString TOOL_CHECKED_OUT = "checked_out";  // 已出库（区别于借用）
const QString TOOL_PENDING     = "pending";      // 待入库（配置层已建未物理入库）

// ── 借用用途（用户在借还清单确认页对借出工具打标）──
const QString PURPOSE_BORROW   = "borrow";       // 借用（默认）
const QString PURPOSE_QUALITY  = "quality";      // 质检
const QString PURPOSE_DAMAGE   = "damage";       // 报损

/**
 * @brief 判断用途取值是否合法
 * @param purpose 待校验的用途字符串
 * @return true=borrow/quality/damage 三者之一，false=其他取值
 */
inline bool isPurposeValid(const QString& purpose) {
    return purpose == PURPOSE_BORROW || purpose == PURPOSE_QUALITY || purpose == PURPOSE_DAMAGE;
}
} // namespace SC
