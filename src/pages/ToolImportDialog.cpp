/**
 * @file ToolImportDialog.cpp
 * @brief 批量导入工具对话框实现 — 提供模板下载与文件上传的界面框架
 * @author 袁燕
 */
#include "ToolImportDialog.h"
#include "utils/StyleHelper.h"
#include "utils/LayoutHelper.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QStandardPaths>
#include <QFrame>

/**
 * @brief 构造工具导入对话框
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
ToolImportDialog::ToolImportDialog(QWidget* parent)
    : BaseDialog(parent, 520)
{
    setDialogTitle(QStringLiteral("批量导入工具"));
    setupContent();
    adjustSize();
    setMinimumHeight(460);
    setMaximumHeight(560);
}

/**
 * @brief 构建对话框内容：模板下载区、文件上传区与底部操作按钮
 */
void ToolImportDialog::setupContent()
{
    auto* cl = contentLayout();

    auto* step1Label = new QLabel(QStringLiteral("步骤一：下载Excel模板"));
    step1Label->setStyleSheet(StyleHelper::labelText());
    cl->addWidget(step1Label);

    auto* step1Hint = new QLabel(QStringLiteral("请先下载模板，按格式填写工具信息后保存。\n支持 Excel / WPS 打开编辑，保存为 .xlsx 或 .csv 格式均可。"));
    step1Hint->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#888;background:transparent;padding-bottom:2px;");
    step1Hint->setWordWrap(true);
    cl->addWidget(step1Hint);

    m_downloadBtn = new QPushButton(QStringLiteral("  下载Excel模板"));
    m_downloadBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_downloadBtn->setCursor(Qt::PointingHandCursor);
    m_downloadBtn->setEnabled(false);
    m_downloadBtn->setStyleSheet(
        "QPushButton{background:#e8f5e9;color:#2e7d32;border:2px solid #4caf50;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:disabled{background:#f2f2f2;color:#aaa;border:2px solid #ddd;}"
    );
    cl->addWidget(m_downloadBtn);

    auto* sep = new QFrame();
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("background:#eef0f3;max-height:1px;margin:4px 0;");
    cl->addWidget(sep);

    auto* step2Label = new QLabel(QStringLiteral("步骤二：上传编辑后的文件"));
    step2Label->setStyleSheet(StyleHelper::labelText());
    cl->addWidget(step2Label);

    auto* fileRow = new QHBoxLayout();
    fileRow->setSpacing(10);

    m_filePathEdit = new QLineEdit();
    m_filePathEdit->setReadOnly(true);
    m_filePathEdit->setPlaceholderText(QStringLiteral("请选择已编辑的Excel或CSV文件..."));
    m_filePathEdit->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_filePathEdit->setStyleSheet(
        "QLineEdit{padding:0 14px;border:2px solid #e0e0e0;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";background:#fafafa;color:#333;}"
    );

    auto* selectFileBtn = new QPushButton(QStringLiteral("选择文件"));
    selectFileBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    selectFileBtn->setMinimumWidth(100);
    selectFileBtn->setCursor(Qt::PointingHandCursor);
    selectFileBtn->setStyleSheet(
        "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:hover{background:#3d8ae0;}"
    );
    connect(selectFileBtn, &QPushButton::clicked, this, &ToolImportDialog::onSelectFile);

    fileRow->addWidget(m_filePathEdit, 1);
    fileRow->addWidget(selectFileBtn);
    cl->addLayout(fileRow);

    m_fileStatusLabel = new QLabel();
    m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + ";color:#999;background:transparent;");
    m_fileStatusLabel->setWordWrap(true);
    cl->addWidget(m_fileStatusLabel);

    auto* bl = buttonLayout();
    LayoutHelper::clearItems(bl);
    bl->addStretch();

    auto* cancelBtn = new QPushButton(QStringLiteral("取消"));
    cancelBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    cancelBtn->setMinimumWidth(110);
    cancelBtn->setCursor(Qt::PointingHandCursor);
    cancelBtn->setStyleSheet(
        "QPushButton{background:#fff;color:#666;border:2px solid #ddd;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:hover{background:#f5f5f5;}"
    );
    connect(cancelBtn, &QPushButton::clicked, this, &ToolImportDialog::onCancel);

    m_confirmBtn = new QPushButton(QStringLiteral("确认导入"));
    m_confirmBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_confirmBtn->setMinimumWidth(120);
    m_confirmBtn->setCursor(Qt::PointingHandCursor);
    m_confirmBtn->setEnabled(false);
    m_confirmBtn->setStyleSheet(
        "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:700;}"
        "QPushButton:hover{background:#3d8ae0;}"
        "QPushButton:disabled{background:#c0c0c0;color:#fff;}"
    );

    bl->addWidget(cancelBtn);
    bl->addWidget(m_confirmBtn);
}

/**
 * @brief 选择导入文件并回显文件路径
 */
void ToolImportDialog::onSelectFile()
{
    QString filePath = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("选择导入文件"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
        QStringLiteral("Excel/CSV文件 (*.xlsx *.xls *.csv);;所有文件 (*.*)")
    );

    if (filePath.isEmpty()) return;

    m_filePath = filePath;
    m_filePathEdit->setText(filePath);

    QFileInfo fi(filePath);
    m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#1565c0;font-weight:600;background:transparent;");
    m_fileStatusLabel->setText(QStringLiteral("已选择：%1 (%2 KB)").arg(fi.fileName()).arg(fi.size() / 1024));
}

/**
 * @brief 关闭对话框
 */
void ToolImportDialog::onCancel()
{
    reject();
}
