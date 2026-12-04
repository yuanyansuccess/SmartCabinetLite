/**
 * @file TableHeaderFilter.h
 * @brief 表头筛选按钮组件声明，用于表格列头的单选或多选筛选
 * @author 袁燕
 */
#pragma once
#include <QPushButton>
#include <QWidget>
#include <QPoint>
#include <QStringList>

class QEvent;

/**
 * @brief 表头筛选按钮，点击弹出选项面板勾选列筛选值
 * @details 本组件维护一列候选值与已选值，筛选面板独立弹出。
 *          调用方在 selectionChanged 信号中读取已选值自行过滤数据；空列表表示不过滤（显示全部）。
 *          singleSelect 为 true 时面板内选项互斥，同一时刻只保留一个已选值。
 *          自定义表头 FilterHeaderView 可通过 showPopupAt 在箭头处弹出本面板。
 */
class TableHeaderFilter : public QPushButton {
    Q_OBJECT
public:
    /// 构造表头筛选按钮，title 为表头文字，singleSelect 为 true 时启用单选
    explicit TableHeaderFilter(const QString& title, QWidget* parent = nullptr,
                               bool singleSelect = false);
    ~TableHeaderFilter();

    /// 设置列候选值列表
    void setOptions(const QStringList& options);

    /// 回显已选值，不发射 selectionChanged（初始化用）
    void setSelected(const QStringList& selected);

    /// 读取当前已选值，空列表表示不过滤
    QStringList selected() const;

    /// 清空筛选条件，恢复为不过滤并通知调用方
    void reset();

    /// 在指定全局坐标处弹出筛选面板，供表头箭头点击调用
    void showPopupAt(const QPoint& globalPos);

    /// 关闭当前展开的筛选面板，供表头点击非筛选列时调用
    static void closeActivePopup();

signals:
    /// 用户勾选或清空筛选后发射，selected 为空表示不过滤
    void selectionChanged(const QStringList& selected);

private slots:
    void togglePopup();
    void onOptionToggled(bool checked);
    void onClearFilter();

private:
    /// 点击面板外部或按 Esc 时收起面板；用全局坐标判断，不依赖事件对象类型
    bool eventFilter(QObject* obj, QEvent* event) override;
    /// 判断全局坐标是否落在表头区域内，避免表头点击被当作外部点击误关
    bool isOnHeader(const QPoint& globalPos) const;
    void createPopup(QWidget* host);
    void rebuildPopup();
    void updateButtonText();

    QString m_title;
    QStringList m_options;
    QStringList m_selected;
    bool m_singleSelect = false;
    QWidget* m_popup = nullptr;
    bool m_popupShown = false;
};
