/**
 * @file MaintenanceDialog.cpp
 * @brief 维护弹窗实现：全屏窗口 + 系统设置/系统告警/操作告警/帮助四个分页
 * @author 袁燕
 */
#include "MaintenanceDialog.h"
#include "pages/SystemSettingsPage.h"
#include "pages/AlertLogsPage.h"
#include "utils/StyleHelper.h"
#include "utils/ScreenFit.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QTextBrowser>
#include <QFile>
#include <QShowEvent>

/**
 * @brief 构建维护弹窗并装配四个分页
 * @param parent 父窗口指针
 * @param user 当前登录用户
 */
MaintenanceDialog::MaintenanceDialog(QWidget* parent, const QJsonObject& user)
    : QDialog(parent), m_user(user) {
    setWindowFlags(Qt::Dialog | Qt::FramelessWindowHint);
    setModal(true);
    setStyleSheet("QDialog { background:#ffffff; }");
    setupUI();
}

/**
 * @brief 构建标题栏与四个分页
 */
void MaintenanceDialog::setupUI() {
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    auto* header = new QWidget();
    header->setFixedHeight(68);
    header->setStyleSheet("background:#1a1a2e;");
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(28, 0, 20, 0);

    auto* titleLabel = new QLabel(QStringLiteral("智能工具柜管理系统 · 维护"));
    titleLabel->setStyleSheet("color:#ffffff; " + StyleHelper::fontSize(StyleHelper::Token::FontDisplay) + "; font-weight:bold; background:transparent;");
    headerLayout->addWidget(titleLabel);
    headerLayout->addStretch();

    auto* closeButton = new QPushButton(QStringLiteral("关 闭"));
    closeButton->setCursor(Qt::PointingHandCursor);
    closeButton->setFixedSize(120, 48);
    closeButton->setStyleSheet(
        "QPushButton { background:transparent; color:#ffffff; border:2px solid #4a4a6e;"
        "  border-radius:12px; " + StyleHelper::fontSize(StyleHelper::Token::FontTitle) + "; font-weight:600; }"
        "QPushButton:hover { background:#4da3ff; border-color:#4da3ff; }"
        "QPushButton:pressed { background:#3d8ae0; }");
    connect(closeButton, &QPushButton::clicked, this, &QDialog::accept);
    headerLayout->addWidget(closeButton);
    mainLayout->addWidget(header);

    m_tabWidget = new QTabWidget();
    m_tabWidget->setStyleSheet(QString(
        "QTabWidget::pane { border: none; background: transparent; }"
        "QTabBar::tab { background: #f0f2f5; color: #666; padding: 10px 24px; "
        "  " + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + " font-weight: 600; border-radius: 10px 10px 0 0; "
        "  min-height: 40px; margin-right: 4px; }"
        "QTabBar::tab:selected { background: white; color: %1; border-bottom: 3px solid %1; }"
        "QTabBar::tab:hover { background: #e8f0fe; }"
    ).arg(StyleHelper::primaryColor()));

    m_settingsPage = new SystemSettingsPage(m_tabWidget);
    m_tabWidget->addTab(m_settingsPage, QStringLiteral("系统设置"));

    m_systemAlertPage = new AlertLogsPage(m_tabWidget);
    m_systemAlertPage->setCategory(AlertLogsPage::Category::System);
    m_systemAlertPage->setUser(m_user);
    m_tabWidget->addTab(m_systemAlertPage, QStringLiteral("系统告警"));

    //m_operationAlertPage = new AlertLogsPage(m_tabWidget);
    //m_operationAlertPage->setCategory(AlertLogsPage::Category::Operation);
    //m_operationAlertPage->setUser(m_user);
    //m_tabWidget->addTab(m_operationAlertPage, QStringLiteral("操作告警"));

    auto* helpPage = new QWidget(m_tabWidget);
    auto* helpLayout = new QVBoxLayout(helpPage);
    helpLayout->setContentsMargins(0, 0, 0, 0);
    auto* browser = new QTextBrowser(helpPage);
    browser->setFrameShape(QFrame::NoFrame);
    browser->setStyleSheet(
        "QTextBrowser { background:#ffffff; border:none; padding:8px 16px; }"
        "QScrollBar:vertical { width:10px; background:transparent; }"
        "QScrollBar::handle:vertical { background:#d0d0d0; border-radius:5px; min-height:40px; }");
    QFile manualFile(":/resources/manual.html");
    if (manualFile.open(QIODevice::ReadOnly)) {
        browser->setHtml(QString::fromUtf8(manualFile.readAll()));
        manualFile.close();
    } else {
        browser->setHtml(QStringLiteral("<h2>手册资源加载失败，请联系维护人员。</h2>"));
    }
    helpLayout->addWidget(browser);
    m_tabWidget->addTab(helpPage, QStringLiteral("帮助"));

    mainLayout->addWidget(m_tabWidget, 1);
}

/**
 * @brief 窗口显示时刷新三个业务分页
 * @param event 显示事件
 */
void MaintenanceDialog::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    if (m_settingsPage) m_settingsPage->refresh();
    if (m_systemAlertPage) m_systemAlertPage->refresh();
    if (m_operationAlertPage) m_operationAlertPage->refresh();
}
