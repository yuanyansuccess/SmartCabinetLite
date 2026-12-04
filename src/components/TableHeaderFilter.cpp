/**
 * @file TableHeaderFilter.cpp
 * @brief 表头筛选按钮组件实现
 * @author 袁燕
 */
#include "TableHeaderFilter.h"
#include "utils/StyleHelper.h"
#include <QVBoxLayout>
#include <QScrollArea>
#include <QCheckBox>
#include <QGuiApplication>
#include <QScreen>
#include <QApplication>
#include <QEvent>
#include <QHeaderView>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPointer>

namespace {
QPointer<TableHeaderFilter> s_activeFilter;
}

/**
 * @brief 构造表头筛选按钮
 * @param title 表头显示文字，如"姓名"、"角色"
 * @param parent 父窗口指针
 * @param singleSelect 为 true 时选项互斥，同一时刻只保留一个已选值
 */
TableHeaderFilter::TableHeaderFilter(const QString& title, QWidget* parent, bool singleSelect)
    : QPushButton(parent), m_title(title), m_singleSelect(singleSelect)
{
    updateButtonText();
    setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    setCursor(Qt::PointingHandCursor);
    setStyleSheet(
        "TableHeaderFilter{background:transparent;color:#595959;border:none;border-radius:12px;"
        + StyleHelper::fontSize(StyleHelper::Token::FontLabel)
        + "min-height:48px;padding:0 8px;text-align:right;}"
    );

    createPopup(parent != nullptr ? parent->window() : nullptr);
    qApp->installEventFilter(this);

    connect(this, &QPushButton::clicked, this, &TableHeaderFilter::togglePopup);
}

/**
 * @brief 析构，释放独立弹出的筛选面板
 */
TableHeaderFilter::~TableHeaderFilter()
{
    qApp->removeEventFilter(this);
    if (s_activeFilter == this) {
        s_activeFilter.clear();
    }
    if (m_popup) {
        delete m_popup;
        m_popup = nullptr;
    }
}

/**
 * @brief 关闭当前展开的筛选面板
 */
void TableHeaderFilter::closeActivePopup()
{
    if (s_activeFilter == nullptr) {
        return;
    }
    TableHeaderFilter* active = s_activeFilter.data();
    if (active != nullptr && active->m_popup != nullptr && active->m_popupShown) {
        active->m_popup->hide();
        active->m_popupShown = false;
    }
    s_activeFilter.clear();
}

/**
 * @brief 设置列的候选值列表，仅保留仍在新列表中的已选值
 * @param options 候选值名称列表
 */
void TableHeaderFilter::setOptions(const QStringList& options)
{
    m_options = options;
    QStringList retained;
    for (const QString& item : m_selected) {
        if (options.contains(item)) {
            retained.append(item);
        }
    }
    m_selected = retained;
    rebuildPopup();
    updateButtonText();
}

/**
 * @brief 回显已选值，不通知调用方
 * @param selected 需要勾选的候选值，空列表表示不过滤
 */
void TableHeaderFilter::setSelected(const QStringList& selected)
{
    m_selected = selected;
    const QList<QCheckBox*> boxes = m_popup->findChildren<QCheckBox*>();
    for (QCheckBox* box : boxes) {
        const QString option = box->property("filterOption").toString();
        box->blockSignals(true);
        box->setChecked(m_selected.contains(option));
        box->blockSignals(false);
    }
    updateButtonText();
}

/**
 * @brief 读取当前已选的筛选值
 * @return 已选候选值列表，空列表表示不过滤
 */
QStringList TableHeaderFilter::selected() const
{
    return m_selected;
}

/**
 * @brief 清空筛选条件并通知调用方恢复显示全部
 */
void TableHeaderFilter::reset()
{
    m_selected.clear();
    setSelected(m_selected);
    emit selectionChanged(m_selected);
}

/**
 * @brief 切换筛选面板的显示状态，按钮点击入口
 */
void TableHeaderFilter::togglePopup()
{
    if (m_popupShown) {
        closeActivePopup();
        return;
    }
    showPopupAt(mapToGlobal(QPoint(0, height() + 4)));
}

/**
 * @brief 在指定全局坐标处弹出筛选面板，并把面板回收到屏幕可见范围内
 * @param globalPos 期望弹出位置的全局坐标，通常为表头箭头的正下方
 */
void TableHeaderFilter::showPopupAt(const QPoint& globalPos)
{
    if (m_popupShown) {
        return;
    }
    closeActivePopup();
    QWidget* host = parentWidget() != nullptr ? parentWidget()->window() : nullptr;
    if (host == nullptr) {
        return;
    }
    if (m_popup->parentWidget() != host) {
        m_popup->setParent(host);
    }
    // 有 parent 的顶层 Tool 窗口：既属于模态框子对象树可接收点击，又独立于表格 Z-order
    m_popup->setWindowFlags(Qt::FramelessWindowHint | Qt::Tool | Qt::WindowDoesNotAcceptFocus);
    m_popup->setAttribute(Qt::WA_ShowWithoutActivating, true);
    if (m_popup->layout() == nullptr && !m_options.isEmpty()) {
        rebuildPopup();
    }
    if (m_popup->layout() == nullptr) {
        return;
    }

    m_popup->adjustSize();
    QPoint pos = globalPos;
    const QRect bounds = QGuiApplication::primaryScreen()->availableGeometry();
    if (pos.x() + m_popup->width() > bounds.right()) {
        pos.setX(qMax(bounds.left(), bounds.right() - m_popup->width()));
    }
    if (pos.x() < bounds.left()) {
        pos.setX(bounds.left());
    }
    if (pos.y() + m_popup->height() > bounds.bottom()) {
        const int above = globalPos.y() - m_popup->height() - 8;
        pos.setY(qMax(bounds.top(), above));
    }
    m_popup->move(pos);
    m_popup->show();
    m_popup->raise();
    m_popupShown = true;
    s_activeFilter = this;
}

/**
 * @brief 创建并初始化一个隐藏的筛选面板
 * @param host 面板挂载的宿主窗口，模态对话框内也必须挂在其子控件树上才能接收点击
 */
void TableHeaderFilter::createPopup(QWidget* host)
{
    m_popup = new QWidget(host);
    m_popup->setObjectName(QStringLiteral("filterPopup"));
    m_popup->setAttribute(Qt::WA_StyledBackground, true);
    m_popup->setFixedWidth(240);
    m_popup->setStyleSheet(
        "QWidget#filterPopup{background:#ffffff;border:1px solid #e0e0e0;border-radius:10px;}"
        "QCheckBox{min-height:48px;color:#262626;spacing:10px;"
        + StyleHelper::fontSize(StyleHelper::Token::FontInput) + "}"
        "QCheckBox::indicator{width:20px;height:20px;}"
    );
    m_popup->hide();
}

/**
 * @brief 按当前候选值与已选值重建筛选面板内容
 */
void TableHeaderFilter::rebuildPopup()
{
    QLayout* oldLayout = m_popup->layout();
    if (oldLayout) {
        QLayoutItem* item = nullptr;
        while ((item = oldLayout->takeAt(0)) != nullptr) {
            if (item->widget()) {
                item->widget()->setParent(nullptr);
            }
            delete item;
        }
        delete oldLayout;
    }

    auto* layout = new QVBoxLayout(m_popup);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    auto* checkContainer = new QWidget();
    auto* checkLayout = new QVBoxLayout(checkContainer);
    checkLayout->setContentsMargins(12, 4, 12, 4);
    checkLayout->setSpacing(0);

    for (const QString& option : m_options) {
        auto* box = new QCheckBox(option);
        box->setProperty("filterOption", option);
        box->setChecked(m_selected.contains(option));
        connect(box, &QCheckBox::toggled, this, &TableHeaderFilter::onOptionToggled);
        checkLayout->addWidget(box);
    }

    if (m_options.size() >= 8) {
        auto* scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setWidget(checkContainer);
        scroll->setFixedHeight(qMin(m_options.size(), 8) * StyleHelper::Token::ControlHeightTouch + 8);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        scroll->setStyleSheet(
            "QScrollArea{border:none;background:transparent;}"
            "QScrollBar:vertical{width:8px;background:transparent;}"
            "QScrollBar::handle:vertical{background:#c0c4cc;border-radius:4px;min-height:24px;}"
            "QScrollBar::add-line:vertical{height:0;}"
            "QScrollBar::sub-line:vertical{height:0;}"
        );
        layout->addWidget(scroll);
    } else {
        layout->addWidget(checkContainer);
    }

    auto* clearBtn = new QPushButton(QStringLiteral("清空筛选"));
    clearBtn->setCursor(Qt::PointingHandCursor);
    clearBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    clearBtn->setStyleSheet(
        "QPushButton{background:#ffffff;color:#595959;border:1px solid #e0e0e0;border-radius:12px;"
        + StyleHelper::fontSize(StyleHelper::Token::FontInput) + "}"
        "QPushButton:hover{background:#f5f7fa;}"
    );
    connect(clearBtn, &QPushButton::clicked, this, &TableHeaderFilter::onClearFilter);
    layout->addWidget(clearBtn);
}

/**
 * @brief 处理候选项勾选状态变化，即时更新已选值并通知调用方
 * @param checked 候选项是否被勾选
 */
void TableHeaderFilter::onOptionToggled(bool checked)
{
    auto* box = qobject_cast<QCheckBox*>(sender());
    if (box == nullptr) {
        return;
    }
    const QString option = box->property("filterOption").toString();
    if (option.isEmpty()) {
        return;
    }
    if (checked) {
        if (m_singleSelect) {
            // 单选：只保留当前项，其余选项同步取消勾选，避免静默按 first() 过滤
            m_selected = QStringList{ option };
            const QList<QCheckBox*> boxes = m_popup->findChildren<QCheckBox*>();
            for (QCheckBox* other : boxes) {
                if (other == box) continue;
                other->blockSignals(true);
                other->setChecked(false);
                other->blockSignals(false);
            }
        } else if (!m_selected.contains(option)) {
            m_selected.append(option);
        }
    } else {
        m_selected.removeAll(option);
    }
    updateButtonText();
    emit selectionChanged(m_selected);
}

/**
 * @brief 全局事件过滤器：点击面板与表头以外的区域或按 Esc 时收起面板
 * @param obj 事件来源对象
 * @param event 事件对象
 * @return 交回 Qt 默认处理
 */
bool TableHeaderFilter::eventFilter(QObject* obj, QEvent* event)
{
    if (!s_activeFilter || s_activeFilter.data() != this || !m_popupShown || m_popup == nullptr) {
        return QPushButton::eventFilter(obj, event);
    }
    if (event->type() == QEvent::MouseButtonPress) {
        auto* mouseEvent = static_cast<QMouseEvent*>(event);
        const QPoint globalPos = mouseEvent->globalPosition().toPoint();
        const bool inPopup = m_popup->rect().contains(m_popup->mapFromGlobal(globalPos));
        const bool onSelf = rect().contains(mapFromGlobal(globalPos));
        if (!inPopup && !onSelf && !isOnHeader(globalPos)) {
            closeActivePopup();
        }
    } else if (event->type() == QEvent::KeyPress) {
        auto* keyEvent = static_cast<QKeyEvent*>(event);
        if (keyEvent->key() == Qt::Key_Escape) {
            closeActivePopup();
        }
    }
    return QPushButton::eventFilter(obj, event);
}

/**
 * @brief 判断全局坐标是否落在任意表头视图内
 * @param globalPos 屏幕全局坐标
 * @return true=落在表头区域内，表头点击交给 FilterHeaderView 处理
 */
bool TableHeaderFilter::isOnHeader(const QPoint& globalPos) const
{
    QWidget* widget = QApplication::widgetAt(globalPos);
    while (widget != nullptr) {
        if (widget->inherits("QHeaderView")) {
            return true;
        }
        widget = widget->parentWidget();
    }
    return false;
}

/**
 * @brief 清空全部已选值、关闭面板并通知调用方恢复显示全部
 */
void TableHeaderFilter::onClearFilter()
{
    m_selected.clear();
    setSelected(m_selected);
    closeActivePopup();
    emit selectionChanged(m_selected);
}

/**
 * @brief 刷新按钮文字，仅保留右侧下拉三角占位
 * @details 表头文字由表格自身绘制，控制器隐藏后按钮只作弹窗入口，不重复显示标题
 */
void TableHeaderFilter::updateButtonText()
{
    setText(QString(QChar(0x25BE)));
}
