/**
 * @file ToolDetailDialog.h
 * @brief 工具详情对话框 — 全屏展示本机组工具清单及状态、机组表头筛选
 * @author 袁燕
 */
#pragma once
#include <QDialog>
#include <QJsonObject>
#include <QStringList>
#include <QVector>

class QTableWidget;
class FilterHeaderView;
class TableHeaderFilter;

/**
 * @brief 工具详情对话框，七列表格展示工具，状态单选、机组多选表头筛选
 */
class ToolDetailDialog : public QDialog {
    Q_OBJECT
public:
    /**
     * @brief 构造工具详情对话框
     * @param parent 父窗口
     * @param machineGroupId 本机机组ID，大于0时只显示该机组工具
     * @param user 当前登录用户，保留供后续权限扩展
     */
    explicit ToolDetailDialog(QWidget* parent, int machineGroupId, const QJsonObject& user);

private slots:
    /// 表头筛选条件变化时隐藏不匹配的行
    void applyFilters();

private:
    /// 与表格行一一对应的展示数据，用于筛选比对
    struct RowEntry {
        QString airNo;      ///< 空军编号（飞机号+序号，为空回退工具编号）
        QString groupName;  ///< 机组名称
        QString status;     ///< 状态文案（含报损/送检子状态）
        bool borrowed = false; ///< 是否属于已借出大类（报损/送检归入此类）
    };

    void buildUi();                ///< 构建标题栏与工具表格
    void loadTools();              ///< 一次查询本机组全部工具并填充表格
    void setupHeaderFilters();     ///< 创建状态/机组筛选控制器并注册到自绘表头

    int m_machineGroupId = 0;                     ///< 本机机组ID
    QJsonObject m_user;                           ///< 当前登录用户
    QTableWidget* m_table = nullptr;              ///< 工具明细表格
    FilterHeaderView* m_filterHeader = nullptr;   ///< 自绘筛选三角的表头视图
    TableHeaderFilter* m_statusFilter = nullptr;  ///< 状态单选表头筛选
    TableHeaderFilter* m_groupFilter = nullptr;   ///< 机组多选表头筛选
    QVector<RowEntry> m_rows;                     ///< 与表格行一一对应的展示数据
};
