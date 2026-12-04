/**
 * @file ToolDAOMapping.cpp
 * @brief 位置映射写操作与按名查ID辅助
 * @author 袁燕
 */
#include "ToolDAO.h"
#include "DatabaseManager.h"
#include "common/PositionFormatter.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDebug>
#include "common/Constants.h"

namespace db {

namespace {

// 位置维度查询的公共列清单与表关联：在库位置、已借出位置两处查询共用这一份，
// 改列时只改这里，避免漏改一处造成字段错位
const QString kPositionSelectSql =
    QStringLiteral("SELECT m.mapping_id, t.tool_id, t.tool_code, t.tool_name, t.spec, "
                    "c.cabinet_name, m.layer, m.position "
                    "FROM tool_position_mapping m "
                    "JOIN tool_info t ON m.tool_id=t.tool_id "
                    "JOIN tool_cabinet c ON m.cabinet_id=c.cabinet_id ");

/**
 * @brief 把位置维度查询的一行组装成结果对象
 * @param query 已执行到当前行的查询，取值顺序与 kPositionSelectSql 的列顺序一致
 * @return 含 mappingId/toolId/toolCode/toolName/spec/cabinetName/layer/position 的对象
 */
QJsonObject positionRowFromQuery(const QSqlQuery& query)
{
    QJsonObject row;
    row["mappingId"]   = query.value(0).toInt();
    row["toolId"]      = query.value(1).toInt();
    row["toolCode"]    = query.value(2).toString();
    row["toolName"]    = query.value(3).toString();
    row["spec"]        = query.value(4).toString();
    row["cabinetName"] = query.value(5).toString();
    row["layer"]       = query.value(6).toString();
    row["position"]    = query.value(7).toString();
    return row;
}

} // namespace

/**
 * @brief 查询工具简要列表
 * @param categoryId 工具品类编号；<=0 表示不限品类
 * @return 元素含 toolId、toolCode、toolName 的数组，供下拉框使用
 */
QJsonArray ToolDAO::allToolsSimple(int categoryId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    if (categoryId > 0)
        q.prepare("SELECT tool_id, tool_code, tool_name FROM tool_info WHERE category_id = ? ORDER BY tool_id");
    else
        q.prepare("SELECT tool_id, tool_code, tool_name FROM tool_info ORDER BY tool_id");
    if (categoryId > 0)
        q.bindValue(0, categoryId);
    if (!safeExec(q)) qWarning() << "[ToolDAO::allToolsSimple] 查询工具简要清单失败";
    QJsonArray arr;
    while (q.next()) {
        QJsonObject obj;
        obj["toolId"]   = q.value(0).toInt();
        obj["toolCode"] = q.value(1).toString();
        obj["toolName"] = q.value(2).toString();
        arr.append(obj);
    }
    return arr;
}

/**
 * @brief 查询指定柜体层位是否已存在对照关系
 * @param cabinetId 柜体ID
 * @param layer 层号
 * @param position 位号
 * @return 含 mappingId 与 occupier 的对象；该位置未配置时返回空对象
 */
QJsonObject ToolDAO::checkPositionMappingExists(int cabinetId, const QString& layer, const QString& position)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare("SELECT m.mapping_id, t.tool_name FROM tool_position_mapping m "
              "JOIN tool_info t ON m.tool_id=t.tool_id "
              "WHERE m.cabinet_id=? AND m.layer=? AND m.position=?");
    q.addBindValue(cabinetId);
    q.addBindValue(layer);
    q.addBindValue(position);
    if (!safeExec(q)) qWarning() << "[ToolDAO::checkPositionMappingExists] 查询位置对照关系失败";
    QJsonObject obj;
    if (q.next()) {
        obj["mappingId"] = q.value(0).toInt();
        obj["occupier"]  = q.value(1).toString();
    }
    return obj;
}

/**
 * @brief 新增位置对照关系
 * @param toolId 工具ID
 * @param cabinetId 柜体ID
 * @param layer 层号
 * @param position 位号
 * @param status 初始状态，默认待入库
 * @return true=新增成功
 */
bool ToolDAO::insertPositionMapping(int toolId, int cabinetId, const QString& layer, const QString& position, const QString& status)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare("INSERT INTO tool_position_mapping (tool_id, cabinet_id, layer, position, status) VALUES (?, ?, ?, ?, ?)");
    q.addBindValue(toolId);
    q.addBindValue(cabinetId);
    q.addBindValue(layer);
    q.addBindValue(position);
    q.addBindValue(status);
    return safeExec(q);
}

/**
 * @brief 查询本机组柜内没有工具的已登记货位，供工具导入模板选择
 * @param machineGroupId 机组编号；<=0 时直接返回空数组
 * @return 货位数组，每项含 mappingId、cabinetId、cabinetName、layer、position、posDisplay
 */
QJsonArray ToolDAO::findAvailablePositions(int machineGroupId)
{
    QJsonArray arr;
    if (machineGroupId <= 0) return arr;

    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare(QStringLiteral(
        "SELECT m.mapping_id, m.cabinet_id, c.cabinet_name, m.layer, m.position "
        "FROM tool_position_mapping m "
        "JOIN tool_cabinet c ON m.cabinet_id=c.cabinet_id "
        "JOIN tool_info t ON m.tool_id=t.tool_id "
        "WHERE t.machine_group_id=? AND m.status<>? "
        "ORDER BY m.layer, m.position"));
    q.addBindValue(machineGroupId);
    q.addBindValue(SC::TOOL_IN_STOCK);
    if (!safeExec(q)) {
        qWarning() << "[ToolDAO::findAvailablePositions] 查询可选货位失败";
        return arr;
    }
    while (q.next()) {
        QJsonObject obj;
        obj["mappingId"]   = q.value(0).toInt();
        obj["cabinetId"]   = q.value(1).toInt();
        obj["cabinetName"] = q.value(2).toString();
        obj["layer"]       = q.value(3).toString();
        obj["position"]    = q.value(4).toString();
        obj["posDisplay"]  = common::formatPosition(obj["cabinetName"].toString(),
                                                    obj["layer"].toString(),
                                                    obj["position"].toString());
        arr.append(obj);
    }
    return arr;
}

/**
 * @brief 把柜内没有工具的货位记录分配给新工具，并置为在库状态
 * @param mappingId 货位记录编号
 * @param toolId 新工具ID
 * @return 货位当前非在库且更新成功返回true；货位不存在、已被占用或写入失败返回false
 */
bool ToolDAO::bindAvailablePosition(int mappingId, int toolId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare(QStringLiteral("UPDATE tool_position_mapping SET tool_id=?, status=? "
                             "WHERE mapping_id=? AND status<>?"));
    q.addBindValue(toolId);
    q.addBindValue(SC::TOOL_IN_STOCK);
    q.addBindValue(mappingId);
    q.addBindValue(SC::TOOL_IN_STOCK);
    return safeExec(q) && q.numRowsAffected() > 0;
}

/**
 * @brief 按柜体名称前缀匹配出柜体ID（取排在最前面的一个）
 * @param prefix 柜体名称前缀，如 "A" 可匹配 "A柜""A区"等
 * @return 命中的柜体ID；没有匹配项时返回 -1
 */
int ToolDAO::findCabinetIdByPrefix(const QString& prefix)
{
    QSqlQuery q = query("SELECT cabinet_id FROM tool_cabinet "
                        "WHERE cabinet_name LIKE ? ORDER BY cabinet_id LIMIT 1",
                        { prefix + "%" });
    return q.next() ? q.value(0).toInt() : -1;
}

/**
 * @brief 在库位置明细（位置维度，出库下拉用）：一条映射记录=一个在库位置
 * @param machineGroupId 机组编号，用于按机组隔离数据
 * @return 在库位置数组，每项含 mappingId、工具信息与柜体层位信息
 */
QJsonArray ToolDAO::findAllInStockPositions(int machineGroupId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    const QString sql = kPositionSelectSql
        + QStringLiteral("WHERE m.status='in_stock'%1 "
                         "ORDER BY c.cabinet_name, m.layer, m.position").arg(
            machineGroupId > 0 ? QStringLiteral(" AND t.machine_group_id=?") : QString());
    q.prepare(sql);
    if (machineGroupId > 0) {
        q.addBindValue(machineGroupId);
    }
    safeExec(q);
    QJsonArray arr;
    while (q.next()) {
        arr.append(positionRowFromQuery(q));
    }
    return arr;
}

/**
 * @brief 已借出未归还的位置明细（位置维度，出库下拉用）：借出的工具仍占用原位置记录
 * @param machineGroupId 机组编号，用于按机组隔离数据；<=0 表示不限机组
 * @return 查询结果数组，元素字段与 findAllInStockPositions 一致（mappingId/toolId/toolCode/toolName/spec/cabinetName/layer/position）
 * @note  这类工具不在柜内，转出库时不需要开箱；出库动作走映射表状态更新（borrowed → checked_out）
 */
QJsonArray ToolDAO::findBorrowedOutPositions(int machineGroupId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    const QString sql = kPositionSelectSql
        + QStringLiteral("WHERE m.status='borrowed'%1 "
                         "ORDER BY c.cabinet_name, m.layer, m.position").arg(
            machineGroupId > 0 ? QStringLiteral(" AND t.machine_group_id=?") : QString());
    q.prepare(sql);
    if (machineGroupId > 0) {
        q.addBindValue(machineGroupId);
    }
    safeExec(q);
    QJsonArray arr;
    while (q.next()) {
        arr.append(positionRowFromQuery(q));
    }
    return arr;
}

/**
 * @brief 全货位基线（出入库页全柜核对用）：本机组全部已登记货位，含空位
 * @param machineGroupId 机组编号，用于按机组隔离数据；<=0 表示不限机组
 * @return 查询结果数组，字段与 findAllInStockPositions 完全一致；
 *         非在库货位（空位、待入库、已出库、已借出）的 toolId/toolCode/toolName/spec 为空
 * @note  与 findAllInStockPositions 的区别：后者只返回 in_stock（有工具在柜）的货位，
 *        本方法返回全部已登记货位（in_stock/pending/checked_out/borrowed 各一条），
 *        空位货位照样返回，用于全柜核对时把"登记过但当前空着"的货位也纳入比对，
 *        避免空位被误判成未登记工具（Extra）。
 *        只有 in_stock 才代表工具在柜：pending 是待入库、checked_out 是已出库取出、
 *        borrowed 是已借出，这三种状态工具都不在柜内，若照样带出工具编号，
 *        会被全柜核对当成"柜内应有工具却为空"而误报账实不符。
 *        机组过滤必须下沉到 LEFT JOIN 的 ON 子句：写成 WHERE 会让空位（tool_id 为空）
 *        被 WHERE 排除，退化成只保留有工具的行（与 findAllInStockPositions 等价，失去意义）。
 */
QJsonArray ToolDAO::findAllRegisteredPositions(int machineGroupId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    const QString sql = QStringLiteral(
        "SELECT m.mapping_id, "
        "CASE WHEN m.status='in_stock' THEN COALESCE(t.tool_id,0) ELSE 0 END, "
        "CASE WHEN m.status='in_stock' THEN COALESCE(t.tool_code,'') ELSE '' END, "
        "CASE WHEN m.status='in_stock' THEN COALESCE(t.tool_name,'') ELSE '' END, "
        "CASE WHEN m.status='in_stock' THEN COALESCE(t.spec,'') ELSE '' END, "
        "c.cabinet_name, m.layer, m.position "
        "FROM tool_position_mapping m "
        "JOIN tool_cabinet c ON m.cabinet_id=c.cabinet_id "
        "LEFT JOIN tool_info t ON t.tool_id=m.tool_id%1 "
        "ORDER BY c.cabinet_name, m.layer, m.position")
        .arg(machineGroupId > 0
                 ? QStringLiteral(" AND t.machine_group_id=?")
                 : QString());
    q.prepare(sql);
    if (machineGroupId > 0) {
        q.addBindValue(machineGroupId);
    }
    safeExec(q);
    QJsonArray arr;
    while (q.next()) {
        arr.append(positionRowFromQuery(q));
    }
    return arr;
}

/**
 * @brief 统计工具in_stock位置数
 * @param toolId 工具唯一标识 tool_id
 * @return 在库位置数量；查询失败或无在库位置返回 0
 */
int ToolDAO::countInStockPositions(int toolId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare("SELECT COUNT(*) FROM tool_position_mapping WHERE tool_id=? AND status='in_stock'");
    q.addBindValue(toolId);
    if (safeExec(q) && q.next()) return q.value(0).toInt();
    return 0;
}

/**
 * @brief 查询映射表状态
 * @param mappingId 位置映射编号
 * @return 映射表状态字符串；查询失败或映射不存在时返回空串
 */
QString ToolDAO::findMappingStatus(int mappingId)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare("SELECT status FROM tool_position_mapping WHERE mapping_id=?");
    q.addBindValue(mappingId);
    if (safeExec(q) && q.next()) return q.value(0).toString();
    return QString();
}

/**
 * @brief 按位置条件更新映射表状态（原子CAS，防止并发覆盖）
 * @param toolId 工具唯一标识 tool_id
 * @param cabinetId 柜体编号
 * @param layer 层号
 * @param position 位号
 * @param newStatus 要写入的目标状态值
 * @param expectedStatus 期望的当前状态值，与库内不一致则更新失败（乐观锁）
 * @return 操作是否成功（true=成功，false=失败）
 */
bool ToolDAO::updateMappingByPosition(int toolId, int cabinetId, const QString& layer,
                                       const QString& position, const QString& newStatus,
                                       const QString& expectedStatus)
{
    QSqlDatabase db = getDb();
    QSqlQuery q(db);
    q.prepare("UPDATE tool_position_mapping SET status=? "
              "WHERE tool_id=? AND cabinet_id=? AND layer=? AND position=? AND status=?");
    q.addBindValue(newStatus);
    q.addBindValue(toolId);
    q.addBindValue(cabinetId);
    q.addBindValue(layer);
    q.addBindValue(position);
    q.addBindValue(expectedStatus);
    return safeExec(q) && q.numRowsAffected() > 0;
}

} // namespace db
