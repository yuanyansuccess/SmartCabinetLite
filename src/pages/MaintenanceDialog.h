/**
 * @file MaintenanceDialog.h
 * @brief 维护弹窗：集中承载系统设置、系统告警、操作告警与帮助四个分页
 * @author 袁燕
 */
#pragma once
#include <QDialog>
#include <QJsonObject>


class QTabWidget;
class QWidget;
class QShowEvent;

class SystemSettingsPage;
class AlertLogsPage;

/**
 * @brief 维护弹窗，全屏显示系统设置、系统告警、操作告警与帮助四个分页
 */
class MaintenanceDialog : public QDialog {
    Q_OBJECT
public:
    /**
     * @brief 构建维护弹窗
     * @param parent 父窗口指针
     * @param user 当前登录用户
     */
    explicit MaintenanceDialog(QWidget* parent, const QJsonObject& user);

protected:
    /**
     * @brief 窗口显示时刷新三个业务分页
     * @param event 显示事件
     */
    void showEvent(QShowEvent* event) override;

private:
    void setupUI();

    QTabWidget* m_tabWidget = nullptr;
    SystemSettingsPage* m_settingsPage = nullptr;
    AlertLogsPage* m_systemAlertPage = nullptr;
    AlertLogsPage* m_operationAlertPage = nullptr;
    QJsonObject m_user;
};
