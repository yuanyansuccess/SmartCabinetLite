/**
 * @file DelayedComboBox.cpp
 * @brief 触屏姓名下拉框实现：主窗口内浮层列表
 * @author 袁燕
 */
#include "DelayedComboBox.h"
#include "utils/StyleHelper.h"
#include <QApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>

DelayedComboBox::DelayedComboBox(QWidget* parent) : QComboBox(parent) {
    m_listPopup = new QListWidget();
    m_listPopup->setObjectName(QStringLiteral("delayedComboList"));
    m_listPopup->setUniformItemSizes(true);
    m_listPopup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_listPopup->setStyleSheet(
        "QListWidget{background:#ffffff;border:1px solid #d0d7de;border-radius:12px;"
        + StyleHelper::fontSize(StyleHelper::Token::FontInput) + "color:#1a1a2e;}"
        "QListWidget::item{min-height:48px;padding:8px 16px;border-bottom:1px solid #eef0f3;}"
        "QListWidget::item:selected{background:#4da3ff;color:#ffffff;border-radius:8px;}"
        "QListWidget::item:hover{background:#eaf3ff;}"
    );
    connect(m_listPopup, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        const int index = item->data(Qt::UserRole).toInt();
        if (index >= 0 && index < count()) {
            setCurrentIndex(index);
            emit activated(index);
        }
        closeListPopup();
    });
    qApp->installEventFilter(this);
}

DelayedComboBox::~DelayedComboBox() {
    qApp->removeEventFilter(this);
    delete m_listPopup;
}

/**
 * @brief 鼠标按下只接收事件，展开放到释放之后，避开同手势残留事件
 * @param event 鼠标事件
 * @return 无
 */
void DelayedComboBox::mousePressEvent(QMouseEvent* event) {
    event->accept();
}

/**
 * @brief 同手势结束后在下一事件循环展开列表
 * @param event 鼠标事件
 * @return 无
 */
void DelayedComboBox::mouseReleaseEvent(QMouseEvent* event) {
    event->accept();
    QMetaObject::invokeMethod(this, [this]() {
        if (isVisible()) {
            showListPopup();
        }
    }, Qt::QueuedConnection);
}

/**
 * @brief 把列表挂到主窗口作为浮层，定位到控件下方并留在窗口可见范围内
 * @param 无
 * @return 无
 */
void DelayedComboBox::showListPopup() {
    QWidget* top = window();
    if (!top) {
        return;
    }
    if (m_listPopup->isVisible()) {
        closeListPopup();
        return;
    }
    rebuildList();

    m_listPopup->setParent(top);
    m_listPopup->setWindowFlags(Qt::Widget);
    m_listPopup->setAttribute(Qt::WA_StyledBackground, true);

    QPoint pos = top->mapFromGlobal(mapToGlobal(QPoint(0, height() + 2)));
    const int popupWidth = qMax(width(), 400);
    const int popupHeight = qMin(m_listPopup->sizeHint().height(), top->height() / 2);
    if (pos.x() + popupWidth > top->width()) {
        pos.setX(top->width() - popupWidth);
    }
    if (pos.y() + popupHeight > top->height()) {
        pos.setY(top->mapFromGlobal(mapToGlobal(QPoint(0, 0))).y() - popupHeight - 2);
    }
    m_listPopup->setGeometry(QRect(pos, QSize(popupWidth, popupHeight)));
    m_listPopup->raise();
    m_listPopup->show();
}

/**
 * @brief 收起列表浮层
 * @param 无
 * @return 无
 */
void DelayedComboBox::closeListPopup() {
    if (m_listPopup) {
        m_listPopup->hide();
    }
}

/**
 * @brief 按当前选项重建列表内容并高亮当前项
 * @param 无
 * @return 无
 */
void DelayedComboBox::rebuildList() {
    m_listPopup->clear();
    for (int i = 0; i < count(); ++i) {
        auto* item = new QListWidgetItem(itemText(i));
        item->setData(Qt::UserRole, i);
        item->setSizeHint(QSize(m_listPopup->width(), StyleHelper::Token::ControlHeightTouch));
        m_listPopup->addItem(item);
    }
    m_listPopup->setCurrentRow(currentIndex());
}

/**
 * @brief 点击列表外部或按 Esc 时收起列表
 * @param obj 事件来源对象
 * @param event 事件对象
 * @return 交回 Qt 默认处理
 */
bool DelayedComboBox::eventFilter(QObject* obj, QEvent* event) {
    if (m_listPopup && m_listPopup->isVisible()) {
        if (event->type() == QEvent::MouseButtonPress) {
            auto* mouseEvent = static_cast<QMouseEvent*>(event);
            const QPoint globalPos = mouseEvent->globalPosition().toPoint();
            const bool inList = m_listPopup->rect().contains(m_listPopup->mapFromGlobal(globalPos));
            if (!inList && !rect().contains(mapFromGlobal(globalPos))) {
                closeListPopup();
            }
        } else if (event->type() == QEvent::KeyPress) {
            auto* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->key() == Qt::Key_Escape) {
                closeListPopup();
            }
        }
    }
    return QComboBox::eventFilter(obj, event);
}

/**
 * @brief 外部请求隐藏原生弹窗时同步收起列表浮层
 * @param 无
 * @return 无
 */
void DelayedComboBox::hidePopup() {
    closeListPopup();
    QComboBox::hidePopup();
}
