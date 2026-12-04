/**
 * @file DelayedComboBox.h
 * @brief 触屏姓名下拉框：主窗口内浮层列表，避免原生弹窗被系统收起
 * @author 袁燕
 */
#pragma once
#include <QComboBox>
#include <QListWidget>

class QEvent;
class QMouseEvent;

/// 姓名选择等触屏下拉场景专用：按下后展开列表浮层，点选项即选中并收起
class DelayedComboBox : public QComboBox {
    Q_OBJECT
public:
    /// 构造下拉框并创建列表浮层
    /// @param parent 父对象指针
    explicit DelayedComboBox(QWidget* parent = nullptr);
    /// 析构：注销全局事件过滤器并释放列表浮层
    ~DelayedComboBox() override;

protected:
    /// 鼠标按下只接收事件，展开放到释放之后
    /// @param event 鼠标事件
    void mousePressEvent(QMouseEvent* event) override;
    /// 同手势结束后在下一事件循环展开列表
    /// @param event 鼠标事件
    void mouseReleaseEvent(QMouseEvent* event) override;
    /// 点击列表外部时收起列表
    /// @param obj 事件来源对象
    /// @param event 事件对象
    /// @return 交回 Qt 默认处理
    bool eventFilter(QObject* obj, QEvent* event) override;
    /// 外部请求隐藏原生弹窗时同步收起列表
    void hidePopup() override;

private:
    /// 把列表挂到主窗口并定位到控件下方
    void showListPopup();
    /// 收起列表
    void closeListPopup();
    /// 按当前选项重建列表内容
    void rebuildList();

    QListWidget* m_listPopup = nullptr;
};
