/**
 * @file FilterHeaderView.cpp
 * @brief 表头视图组件实现，绘制筛选箭头并分发点击到筛选面板
 * @author 袁燕
 */
#include "FilterHeaderView.h"
#include "TableHeaderFilter.h"
#include <QPainter>
#include <QMouseEvent>
#include <QPolygon>
#include <QColor>
#include <QTimer>

/**
 * @brief 构造横向表头视图
 * @param parent 父窗口指针
 */
FilterHeaderView::FilterHeaderView(QWidget* parent)
    : QHeaderView(Qt::Horizontal, parent)
{
}

/**
 * @brief 注册或取消某逻辑列的筛选控制器，并刷新表头绘制
 * @param logicalColumn 表头逻辑列号
 * @param filter 该列对应的筛选控制器，传入 nullptr 表示取消该列筛选
 */
void FilterHeaderView::setFilterColumn(int logicalColumn, TableHeaderFilter* filter)
{
    if (filter == nullptr) {
        m_filters.remove(logicalColumn);
    } else {
        m_filters.insert(logicalColumn, filter);
    }
    viewport()->update();
}

/**
 * @brief 清空全部已注册的筛选列并刷新表头绘制
 */
void FilterHeaderView::clearFilterColumns()
{
    m_filters.clear();
    viewport()->update();
}

/**
 * @brief 绘制表头文字后在已注册列右侧自绘下拉三角
 * @param event 绘制事件
 */
void FilterHeaderView::paintEvent(QPaintEvent* event)
{
    QHeaderView::paintEvent(event);

    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(QStringLiteral("#333333")));

    for (auto it = m_filters.constBegin(); it != m_filters.constEnd(); ++it) {
        const QRect rect = arrowRect(it.key());
        const int size = 9;
        const int cx = rect.center().x();
        const int cy = rect.center().y() - 1;
        QPolygon triangle;
        triangle << QPoint(cx - size / 2, cy - size / 3)
                 << QPoint(cx + size / 2, cy - size / 3)
                 << QPoint(cx, cy + size / 2);
        painter.drawPolygon(triangle);
    }
}

/**
 * @brief 鼠标按下时点击非筛选列则收起当前筛选面板
 * @param event 鼠标按下事件
 */
void FilterHeaderView::mousePressEvent(QMouseEvent* event)
{
    const int col = logicalIndexAt(event->pos());
    if (col < 0 || !m_filters.contains(col)) {
        TableHeaderFilter::closeActivePopup();
    }
    QHeaderView::mousePressEvent(event);
}

/**
 * @brief 鼠标释放时点击已注册筛选的列即弹出该列筛选面板，其余区域交由基类处理
 * @param event 鼠标释放事件
 * @note 面板延后到下一个事件循环显示，避免鼠标释放事件的后续派发影响面板。
 *       整列均可触发，便于触屏点击
 */
void FilterHeaderView::mouseReleaseEvent(QMouseEvent* event)
{
    const int col = logicalIndexAt(event->pos());
    if (col >= 0 && m_filters.contains(col)) {
        TableHeaderFilter* filter = m_filters.value(col);
        const QRect rect = arrowRect(col);
        const QPoint popupPos = mapToGlobal(QPoint(rect.x(), height() + 4));
        QTimer::singleShot(0, filter, [filter, popupPos]() {
            filter->showPopupAt(popupPos);
        });
        return;
    }
    QHeaderView::mouseReleaseEvent(event);
}

/**
 * @brief 返回指定逻辑列下拉三角的绘制与面板定位矩形
 * @param col 表头逻辑列号
 * @return 该列右侧的箭头矩形，宽 18px、距列右边界 4px，不越出列范围
 */
QRect FilterHeaderView::arrowRect(int col) const
{
    const int arrowWidth = 18;
    const int sectionRight = sectionViewportPosition(col) + sectionSize(col);
    return QRect(sectionRight - arrowWidth - 4, 0, arrowWidth, height());
}
