/**
 * @file LedgerStatsPage.h
 * @brief 导入导出页面 - 人员批量导入、业务复核数据导出、借还统计
 * @author 袁燕
 */
#pragma once
#include <QWidget>
#include <QJsonObject>
#include <QJsonArray>
#include <QLabel>
class QTableWidget;  // 前置声明：仅指针使用，降低编译耦合
#include <QPushButton>
#include <QResizeEvent>

class TableHeaderFilter;  // 表头筛选按钮（统计周期单选）
class FilterHeaderView;  // 自绘筛选三角的表头视图

namespace Ui { class LedgerStatsPage; }  // Qt Designer 生成的静态布局

class LedgerStatsPage : public QWidget {
    Q_OBJECT
public:
    explicit LedgerStatsPage(QWidget* parent = nullptr);
    ~LedgerStatsPage();
    void refresh();

private slots:
    void onExportData();            ///< 导出业务复核视图数据为CSV文件

private:
    void setupUI();
    void loadStats();
    void setupHeaderFilter();       // 创建统计周期筛选控制器并注册到自绘表头
    // 数字滚动动画
    void setStatValue(QLabel* label, int targetValue);
    void showExportSuccess(const QString& path, int rowCount);  // 显示导出成功提示与记录条数

    void updateExportButtonSize();                  // 导入与导出按钮按首页菜单尺寸重算
    void resizeEvent(QResizeEvent* event) override;  // 窗口尺寸变化时自适应按钮尺寸

    Ui::LedgerStatsPage* ui = nullptr;  // 静态布局（LedgerStatsPage.ui）
    QLabel* m_totalBorrowLabel = nullptr;
    QLabel* m_totalReturnLabel = nullptr;
    QLabel* m_currentBorrowedLabel = nullptr;
    QLabel* m_overdueLabel = nullptr;

    FilterHeaderView* m_filterHeader = nullptr;  // 自绘筛选三角的表头视图
    TableHeaderFilter* m_periodHeader = nullptr;  // 分类列表头单选筛选按钮
    QString m_periodValue = QStringLiteral("本月");  // 当前统计周期，供CSV导出使用
    QTableWidget* m_categoryTable;

    QPushButton* m_exportDataBtn;  // 导出数据按钮
};
