/**
 * @file ToolImportDialog.h
 * @brief 批量导入工具对话框 — 模板列由空军编号/工具名称/型号/位置组成，位置从本机组空货位选择
 * @author 袁燕
 */
#pragma once
#include "components/BaseDialog.h"
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QList>

struct ToolImportRow {
    QString airForceNo;   ///< 空军编号（tool_code）
    QString toolName;     ///< 工具名称
    QString spec;         ///< 型号
    QString position;     ///< 货位显示串（层号-位号）
    int     mappingId = 0; ///< 命中的空货位记录编号
    int     lineNumber = 0;///< 文件行号，用于报错定位
};

struct ToolImportResult {
    int successCount = 0;
    int failCount = 0;
    QStringList errors;
};

class ToolImportDialog : public BaseDialog {
    Q_OBJECT
public:
    /// 构造工具导入对话框
    explicit ToolImportDialog(QWidget* parent = nullptr);

protected:
    /// 构建对话框内容区
    void setupContent() override;

private slots:
    void onDownloadTemplate(); ///< 生成并保存工具导入模板
    void onSelectFile();       ///< 选择导入文件并回显路径
    void onConfirm();          ///< 校验并导入工具
    void onCancel();           ///< 关闭对话框

private:
    /// 读取本机组当前没有工具的货位，建立显示串到货位编号的映射
    void loadAvailablePositions();
    /// 刷新可选货位提示区
    void refreshPositionHint();
    /// 生成CSV模板文件（无Excel环境下使用）
    bool generateTemplate(const QString& filePath);
#ifdef Q_OS_WIN
    /// 生成xlsx模板（位置列文本格式+下拉选择，避免被Excel识别成日期）
    bool generateXlsxTemplate(const QString& filePath);
#endif
    /// 解析文件并逐行校验
    ToolImportResult parseFile(const QString& filePath);
    /// 校验模板表头
    bool validateHeaders(const QStringList& headers);
    /// 校验单行数据（同时回填命中的货位编号）
    QString validateRow(ToolImportRow& row);

    QPushButton* m_downloadBtn = nullptr;
    QLineEdit* m_filePathEdit = nullptr;
    QLabel* m_fileStatusLabel = nullptr;
    QPlainTextEdit* m_positionHint = nullptr;
    QPushButton* m_confirmBtn = nullptr;

    QString m_filePath;
    int m_machineGroupId = 0;
    QMap<QString, int> m_availablePositions;  ///< 货位显示串 → mappingId
    QList<ToolImportRow> m_parsedRows;

    static const QStringList TEMPLATE_HEADERS;
};
