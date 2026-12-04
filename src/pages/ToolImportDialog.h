/**
 * @file ToolImportDialog.h
 * @brief 批量导入工具对话框 — 继承BaseDialog圆角风格，提供模板下载与文件上传的界面框架
 * @author 袁燕
 */
#pragma once
#include "components/BaseDialog.h"
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>

class ToolImportDialog : public BaseDialog {
    Q_OBJECT
public:
    /// 构造工具导入对话框
    explicit ToolImportDialog(QWidget* parent = nullptr);

protected:
    /// 构建对话框内容区
    void setupContent() override;

private slots:
    void onSelectFile();   ///< 选择导入文件并回显路径
    void onCancel();       ///< 关闭对话框

private:
    QPushButton* m_downloadBtn = nullptr;   ///< 下载Excel模板按钮
    QLineEdit* m_filePathEdit = nullptr;    ///< 导入文件路径回显框
    QLabel* m_fileStatusLabel = nullptr;    ///< 文件选择状态提示
    QPushButton* m_confirmBtn = nullptr;    ///< 确认导入按钮
    QString m_filePath;                     ///< 选中的导入文件路径
};
