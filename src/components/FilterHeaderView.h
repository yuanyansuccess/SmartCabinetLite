/**
 * @file FilterHeaderView.h
 * @brief 表头视图组件声明，在表头右侧绘制筛选箭头并触发对应列的筛选面板
 * @author 袁燕
 */
#pragma once
#include <QHeaderView>
#include <QHash>
#include <QRect>

class TableHeaderFilter;

/**
 * @brief 自定义横向表头，负责绘制筛选下拉箭头并弹出筛选面板
 * @details 每个逻辑列可注册一个 TableHeaderFilter，表头在列右侧绘制下拉三角。
 *          点击已注册筛选的列时弹出该列筛选面板，点击其它区域交由基类处理。
 *          表头高度由调用方设置，本类只负责箭头绘制与点击分发。
 */
class FilterHeaderView : public QHeaderView {
public:
    /// 构造横向表头视图，parent 为父窗口
    explicit FilterHeaderView(QWidget* parent = nullptr);

    /// 注册逻辑列的筛选控制器，filter 为 nullptr 时取消该列筛选
    void setFilterColumn(int logicalColumn, TableHeaderFilter* filter);

    /// 清空全部已注册的筛选列
    void clearFilterColumns();

protected:
    /// 绘制表头文字后自绘筛选箭头
    void paintEvent(QPaintEvent* event) override;

    /// 点击非筛选列时收起当前面板，筛选列交由释放事件处理
    void mousePressEvent(QMouseEvent* event) override;

    /// 点击已注册筛选的列弹出筛选面板，其余区域交由基类处理
    /// 在鼠标释放时弹出，便于触屏点击
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    /// 返回指定逻辑列下拉三角的绘制与面板定位矩形
    QRect arrowRect(int col) const;

    QHash<int, TableHeaderFilter*> m_filters;
};
