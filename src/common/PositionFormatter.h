/**
 * @file PositionFormatter.h
 * @brief 位置格式化工具 — 纯字符串处理，无UI依赖，可供DB/Service/Page层共享
 * @author 袁燕
 *
 * 位置格式统一：层号-位号（两位补零，如01-03），不含柜号前缀
 * 用于将cabinet_name/layer/position原始字段格式化为统一精简显示格式
 */
#pragma once

#include <QString>
#include <QRegularExpression>

namespace common {

/// 格式化位置为 01-03 格式
/// @param cabinetName 柜体名称（显示格式不含柜号，参数保留供调用方统一传参）
/// @param layer 层号字符串（提取数字后两位补零，如"3"→"03"，"03层"→"03"）
/// @param position 位号字符串（提取数字后两位补零，如"5"→"05"，"05位"→"05"）
/// @return 格式化后的位置字符串，如"01-03"
inline QString formatPosition(const QString& cabinetName,
                              const QString& layer,
                              const QString& position)
{
    Q_UNUSED(cabinetName);

    QString layerCode = layer;
    layerCode.remove(QRegularExpression("[^0-9]"));
    // ⚠ 不可动：必须按字符串长度补零，不得按数值(toInt()<10)判断——
    // 库中原始值已带前导零（如"03层"），按数值判断会被补成"003"（显示 003-005）
    if (!layerCode.isEmpty() && layerCode.size() < 2)
        layerCode = QStringLiteral("0") + layerCode;

    QString posCode = position;
    posCode.remove(QRegularExpression("[^0-9]"));
    if (!posCode.isEmpty() && posCode.size() < 2)
        posCode = QStringLiteral("0") + posCode;

    return QStringLiteral("%1-%2").arg(layerCode, posCode);
}

/// 把边缘机回报的货位串去掉柜号前缀，规范为统一格式
/// @param raw 边缘机原始货位串，允许带单个字母的柜号前缀
/// @return 去掉柜号前缀后的层号-位号串；输入无前缀时原样返回
inline QString normalizePosition(const QString& raw)
{
    QString pos = raw.trimmed();
    pos.remove(QRegularExpression(QStringLiteral("^[A-Za-z]-")));
    return pos;
}

/// 去掉任意文本中所有货位前的柜号字母前缀，用于告警内容等固化文本显示
/// @param text 可能含 A-01-02 这类货位的任意文本
/// @return 去掉货位柜号前缀后的文本，如 应位于01-02（历史数据同样适用）
inline QString stripCabinetPrefix(const QString& text)
{
    QString result = text;
    result.remove(QRegularExpression(QStringLiteral("[A-Za-z]-(?=[0-9]{2}-[0-9]{2})")));
    return result;
}

} // namespace common
