/**
 * @file ToolImportDialog.cpp
 * @brief 批量导入工具对话框实现 — 模板下载、文件解析与建档入库
 * @author 袁燕
 */
#include "ToolImportDialog.h"
#include "controller/ToolController.h"
#include "db/ToolDAO.h"
#include "common/AppConfig.h"
#include "common/Constants.h"
#include "common/DiskSpaceGuard.h"
#include "components/MessageDialog.h"
#include "model/ToolInfo.h"
#include "utils/StyleHelper.h"
#include "utils/LayoutHelper.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QTextStream>
#include <QStandardPaths>
#include <QApplication>
#include <QProcess>
#include <QDir>
#include <QRegularExpression>
#include <QDebug>
#include <QDateTime>
#include <QFrame>
#include <QJsonArray>
#include <QJsonObject>

namespace {

/**
 * @brief 解析CSV行（支持引号包裹与转义）
 * @param line 已读出的一行文本
 * @return 按逗号或制表符拆分后的字段列表，引号内的逗号不拆分
 */
QStringList parseImportCsvLine(const QString& line)
{
    QStringList fields;
    QString field;
    bool inQuotes = false;
    for (int charIndex = 0; charIndex < line.size(); ++charIndex) {
        QChar ch = line[charIndex];
        if (inQuotes) {
            if (ch == '"') {
                if (charIndex + 1 < line.size() && line[charIndex + 1] == '"') {
                    field += '"';
                    ++charIndex;
                } else {
                    inQuotes = false;
                }
            } else {
                field += ch;
            }
        } else if (ch == '"') {
            inQuotes = true;
        } else if (ch == ',' || ch == '\t') {
            fields.append(field.trimmed());
            field.clear();
        } else {
            field += ch;
        }
    }
    fields.append(field.trimmed());
    return fields;
}

/**
 * @brief 转义CSV字段中的逗号、引号与换行
 * @param field 原始字段文本
 * @return 可直接写入CSV的字段文本
 */
QString escapeImportCsvField(const QString& field)
{
    if (field.contains(',') || field.contains('"') || field.contains('\n')) {
        QString escaped = field;
        escaped.replace('"', "\"\"");
        return '"' + escaped + '"';
    }
    return field;
}

#ifdef Q_OS_WIN
/**
 * @brief 用Excel组件把xlsx文件另存为CSV临时文件
 * @param xlsxPath 待转换的xlsx完整路径
 * @param csvPath 转换成功时回写CSV临时文件路径
 * @return 转换成功返回true；Excel不可用或另存失败返回false
 */
bool convertImportXlsxToCsv(const QString& xlsxPath, QString& csvPath)
{
    const QString stamp = QString::number(QDateTime::currentMSecsSinceEpoch());
    csvPath = QDir::tempPath() + "/smartcabinet_tool_import_" + stamp + ".csv";
    const QString scriptPath = QDir::tempPath() + "/xlsx_to_csv_" + stamp + ".ps1";

    const QString psScript = QStringLiteral(
        "param([string]$Source, [string]$Target)\n"
        "$excel = New-Object -ComObject Excel.Application\n"
        "$excel.Visible = $false\n"
        "$excel.DisplayAlerts = $false\n"
        "try {\n"
        "  $wb = $excel.Workbooks.Open($Source)\n"
        "  $wb.SaveAs($Target, 6)\n"
        "  $wb.Close()\n"
        "  $success = $true\n"
        "} catch {\n"
        "  $success = $false\n"
        "} finally {\n"
        "  $excel.Quit()\n"
        "  [System.Runtime.Interopservices.Marshal]::ReleaseComObject($excel) | Out-Null\n"
        "  if ($success) { exit 0 } else { exit 1 }\n"
        "}\n"
    );
    {
        QFile scriptFile(scriptPath);
        if (!scriptFile.open(QIODevice::WriteOnly)) return false;
        scriptFile.write("\xEF\xBB\xBF");
        scriptFile.write(psScript.toUtf8());
        scriptFile.close();
    }

    QProcess ps;
    ps.start("powershell", { "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", scriptPath,
                             QDir::toNativeSeparators(xlsxPath), QDir::toNativeSeparators(csvPath) });
    ps.waitForFinished(30000);
    const int exitCode = ps.exitCode();
    QFile::remove(scriptPath);
    return exitCode == 0 && QFile::exists(csvPath);
}
#endif

} // namespace

const QStringList ToolImportDialog::TEMPLATE_HEADERS = {
    QStringLiteral("空军编号"),
    QStringLiteral("工具名称"),
    QStringLiteral("型号"),
    QStringLiteral("位置")
};

/**
 * @brief 构造工具导入对话框
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
ToolImportDialog::ToolImportDialog(QWidget* parent)
    : BaseDialog(parent, 560)
{
    setDialogTitle(QStringLiteral("批量导入工具"));
    m_machineGroupId = AppConfig::instance().localMachineGroupId();
    loadAvailablePositions();
    setupContent();
    adjustSize();
    setMinimumHeight(520);
    setMaximumHeight(680);
}

/**
 * @brief 构建对话框内容：模板下载区、可选货位提示、文件上传区与底部操作按钮
 */
void ToolImportDialog::setupContent()
{
    auto* cl = contentLayout();

    auto* step1Label = new QLabel(QStringLiteral("步骤一：下载Excel模板"));
    step1Label->setStyleSheet(StyleHelper::labelText());
    cl->addWidget(step1Label);

    auto* step1Hint = new QLabel(QStringLiteral("模板列：空军编号、工具名称、型号、位置。\n请下载 xlsx 模板：位置列已设为文本格式并带下拉，只能从本机组空货位中选（如 01-05）。"));
    step1Hint->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#888;background:transparent;padding-bottom:2px;");
    step1Hint->setWordWrap(true);
    cl->addWidget(step1Hint);

    m_downloadBtn = new QPushButton(QStringLiteral("  下载Excel模板"));
    m_downloadBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_downloadBtn->setCursor(Qt::PointingHandCursor);
    m_downloadBtn->setStyleSheet(
        "QPushButton{background:#e8f5e9;color:#2e7d32;border:2px solid #4caf50;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:hover{background:#c8e6c9;}"
    );
    connect(m_downloadBtn, &QPushButton::clicked, this, &ToolImportDialog::onDownloadTemplate);
    cl->addWidget(m_downloadBtn);

    auto* posLabel = new QLabel(QStringLiteral("本机组可选位置（当前柜内无工具）："));
    posLabel->setStyleSheet(StyleHelper::labelText());
    cl->addWidget(posLabel);

    m_positionHint = new QPlainTextEdit();
    m_positionHint->setReadOnly(true);
    m_positionHint->setFixedHeight(80);
    m_positionHint->setStyleSheet(
        "QPlainTextEdit{border:2px solid #e0e0e0;border-radius:10px;background:#fafafa;color:#444;padding:4px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";}"
    );
    cl->addWidget(m_positionHint);
    refreshPositionHint();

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
    connect(m_confirmBtn, &QPushButton::clicked, this, &ToolImportDialog::onConfirm);

    bl->addWidget(cancelBtn);
    bl->addWidget(m_confirmBtn);
}

/**
 * @brief 读取本机组柜内没有工具的货位，建立显示串到货位编号的映射
 */
void ToolImportDialog::loadAvailablePositions()
{
    m_availablePositions.clear();
    db::ToolDAO dao;
    QJsonArray positions = dao.findAvailablePositions(m_machineGroupId);
    for (const auto& item : positions) {
        QJsonObject obj = item.toObject();
        QString display = obj.value("posDisplay").toString();
        if (!display.isEmpty()) {
            m_availablePositions.insert(display, obj.value("mappingId").toInt());
        }
    }
}

/**
 * @brief 刷新可选货位提示区
 */
void ToolImportDialog::refreshPositionHint()
{
    if (!m_positionHint) return;
    if (m_availablePositions.isEmpty()) {
        m_positionHint->setPlainText(QStringLiteral("当前机组没有可选的空货位。请先在系统设置中登记货位，或确认柜内工具状态。"));
        return;
    }
    QStringList displays = m_availablePositions.keys();
    QString text = displays.join(QStringLiteral("    "));
    m_positionHint->setPlainText(text);
}

/**
 * @brief 生成并保存工具导入模板
 */
void ToolImportDialog::onDownloadTemplate()
{
    QString defaultPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)
                          + "/工具导入模板.xlsx";
    QString filePath = QFileDialog::getSaveFileName(
        this, QStringLiteral("保存导入模板"), defaultPath,
        QStringLiteral("Excel工作簿 (*.xlsx);;CSV文件 (*.csv);;所有文件 (*.*)"));
    if (filePath.isEmpty()) return;

    bool ok = false;
    if (filePath.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive)) {
#ifdef Q_OS_WIN
        ok = generateXlsxTemplate(filePath);
#else
        if (filePath.endsWith(QStringLiteral(".xlsx"), Qt::CaseInsensitive)) {
            filePath.chop(5);
            filePath += QStringLiteral(".csv");
        }
        ok = generateTemplate(filePath);
#endif
    } else {
        ok = generateTemplate(filePath);
    }
    if (!ok) {
        MessageDialog::showError(this, QStringLiteral("错误"),
            QStringLiteral("模板生成失败。请确认已安装Excel，或改存为.csv格式后手动填写位置（不要用Excel另存）。"));
        return;
    }

    m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#2e7d32;font-weight:600;background:transparent;");
    m_fileStatusLabel->setText(QStringLiteral("模板已下载到：%1\n位置列已锁定为文本并带下拉，请从下拉列表中选择空货位").arg(filePath));
    m_filePathEdit->setText(filePath);
    m_filePath = filePath;
    m_confirmBtn->setEnabled(true);

#ifdef Q_OS_WIN
    QProcess::startDetached("explorer", { "/select,", QDir::toNativeSeparators(filePath) });
#else
    QProcess::startDetached("xdg-open", { filePath });
#endif
}

/**
 * @brief 生成CSV模板文件（UTF-8 BOM，位置列填入本机组空货位示例）
 * @param filePath 模板保存路径
 * @return true=生成成功
 */
bool ToolImportDialog::generateTemplate(const QString& filePath)
{
    DiskGuard::ensureFreePercentForFile(filePath, { QStringLiteral("工具导入模板*.csv") });

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;

    file.write("\xEF\xBB\xBF");

    QStringList escapedHeaders;
    for (const auto& header : TEMPLATE_HEADERS) {
        escapedHeaders.append(escapeImportCsvField(header));
    }
    file.write((escapedHeaders.join(",") + "\n").toUtf8());

    QStringList examplePositions = m_availablePositions.keys();
    for (int index = 0; index < qMin(5, examplePositions.size()); ++index) {
        // 前三列留空由用户填写，位置列给出本机组真实空货位示例
        QString line = QStringLiteral(",,,") + escapeImportCsvField(examplePositions[index]);
        file.write((line + "\n").toUtf8());
    }
    file.close();
    return true;
}

#ifdef Q_OS_WIN
/**
 * @brief 生成xlsx模板：位置列设为文本格式并加下拉，避免 01-01 被Excel识别成日期
 * @param filePath 模板保存路径
 * @return true=生成成功；false=Excel不可用或写入失败
 */
bool ToolImportDialog::generateXlsxTemplate(const QString& filePath)
{
    const QStringList positions = m_availablePositions.keys();
    if (positions.isEmpty()) return false;

    const QString script = QStringLiteral(
        "param([string]$OutPath, [string]$PosList)\n"
        "$ErrorActionPreference = \"Stop\"\n"
        "$excel = $null\n"
        "$wb = $null\n"
        "try {\n"
        "  $excel = New-Object -ComObject Excel.Application\n"
        "  $excel.Visible = $false\n"
        "  $excel.DisplayAlerts = $false\n"
        "  $wb = $excel.Workbooks.Add()\n"
        "  $ws = $wb.Sheets.Item(1)\n"
        "  $ws.Name = \"工具导入\"\n"
        "  $ws.Cells.Item(1,1).Value2 = \"空军编号\"\n"
        "  $ws.Cells.Item(1,2).Value2 = \"工具名称\"\n"
        "  $ws.Cells.Item(1,3).Value2 = \"型号\"\n"
        "  $ws.Cells.Item(1,4).Value2 = \"位置\"\n"
        "  $ws.Range(\"A1:D1\").Font.Bold = $true\n"
        "  $ws.Columns.Item(1).ColumnWidth = 16\n"
        "  $ws.Columns.Item(2).ColumnWidth = 24\n"
        "  $ws.Columns.Item(3).ColumnWidth = 18\n"
        "  $ws.Columns.Item(4).ColumnWidth = 14\n"
        "  $positions = $PosList -split \",\"\n"
        "  $ws.Range(\"D2:D1000\").NumberFormat = \"@\"\n"
        "  for ($i=0; $i -lt $positions.Count; $i++) {\n"
        "    $ws.Cells.Item($i+2,4).Value2 = $positions[$i]\n"
        "  }\n"
        "  $list = $wb.Sheets.Add()\n"
        "  $list.Name = \"Positions\"\n"
        "  $list.Range(\"A1:A1000\").NumberFormat = \"@\"\n"
        "  for ($i=0; $i -lt $positions.Count; $i++) {\n"
        "    $list.Cells.Item($i+1,1).Value2 = $positions[$i]\n"
        "  }\n"
        "  $list.Visible = 0\n"
        "  $dv = $ws.Range(\"D2:D1000\").Validation\n"
        "  $formula = \"Positions!`$A`$1:`$A`$\" + $positions.Count\n"
        "  $dv.Add(3, 1, 1, $formula)\n"
        "  $dv.ShowError = $true\n"
        "  $dv.ErrorTitle = \"位置不合法\"\n"
        "  $dv.ErrorMessage = \"请从下拉列表中选择本机组空货位\"\n"
        "  $wb.SaveAs($OutPath, 51)\n"
        "  $wb.Close($false)\n"
        "  $wb = $null\n"
        "  Add-Type -AssemblyName System.IO.Compression\n"
        "  Add-Type -AssemblyName System.IO.Compression.FileSystem\n"
        "  $zip = [System.IO.Compression.ZipFile]::Open($OutPath, 'Update')\n"
        "  $entry = $zip.GetEntry('xl/worksheets/sheet2.xml')\n"
        "  if ($entry -ne $null) {\n"
        "    $reader = New-Object System.IO.StreamReader($entry.Open())\n"
        "    $xml = $reader.ReadToEnd()\n"
        "    $reader.Close()\n"
        "    $fixed = [regex]::Replace($xml, '<formula1>&quot;(Positions![^<]+)&quot;</formula1>', '<formula1>$1</formula1>')\n"
        "    $entry.Delete()\n"
        "    $newEntry = $zip.CreateEntry('xl/worksheets/sheet2.xml')\n"
        "    $writer = New-Object System.IO.StreamWriter($newEntry.Open())\n"
        "    $writer.Write($fixed)\n"
        "    $writer.Close()\n"
        "  }\n"
        "  $zip.Dispose()\n"
        "} catch {\n"
        "  Write-Error $_.Exception.Message\n"
        "  exit 1\n"
        "} finally {\n"
        "  if ($wb -ne $null) { $wb.Close($false) }\n"
        "  if ($excel -ne $null) {\n"
        "    $excel.Quit()\n"
        "    [System.Runtime.Interopservices.Marshal]::ReleaseComObject($excel) | Out-Null\n"
        "  }\n"
        "}\n"
    );

    const QString scriptPath = QDir::tempPath()
        + "/gen_tool_tpl_" + QString::number(QDateTime::currentMSecsSinceEpoch()) + ".ps1";
    {
        QFile scriptFile(scriptPath);
        if (!scriptFile.open(QIODevice::WriteOnly)) return false;
        scriptFile.write("\xEF\xBB\xBF");
        scriptFile.write(script.toUtf8());
        scriptFile.close();
    }

    QProcess ps;
    ps.start("powershell", { "-NoProfile", "-ExecutionPolicy", "Bypass",
                             "-File", scriptPath, filePath, positions.join(",") });
    ps.waitForFinished(60000);
    const int exitCode = ps.exitCode();
    const QString errText = QString::fromLocal8Bit(ps.readAllStandardError());
    QFile::remove(scriptPath);
    if (!errText.isEmpty()) {
        qWarning() << "[ToolImportDialog] 生成xlsx模板失败:" << errText;
    }
    return exitCode == 0 && QFile::exists(filePath);
}
#endif

/**
 * @brief 选择导入文件并回显文件路径
 */
void ToolImportDialog::onSelectFile()
{
    QString filePath = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择导入文件"),
        QStandardPaths::writableLocation(QStandardPaths::DesktopLocation),
        QStringLiteral("Excel/CSV文件 (*.xlsx *.xls *.csv);;所有文件 (*.*)"));
    if (filePath.isEmpty()) return;

    m_filePath = filePath;
    m_filePathEdit->setText(filePath);
    QFileInfo fi(filePath);
    m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#1565c0;font-weight:600;background:transparent;");
    m_fileStatusLabel->setText(QStringLiteral("已选择：%1 (%2 KB)").arg(fi.fileName()).arg(fi.size() / 1024));
    m_confirmBtn->setEnabled(true);
}

/**
 * @brief 校验并导入工具：编号/位置校验通过后建档并绑定货位
 */
void ToolImportDialog::onConfirm()
{
    if (m_filePath.isEmpty() || !QFile::exists(m_filePath)) {
        MessageDialog::showWarning(this, QStringLiteral("提示"), QStringLiteral("请先选择有效的导入文件"));
        return;
    }
    if (m_availablePositions.isEmpty()) {
        MessageDialog::showWarning(this, QStringLiteral("提示"), QStringLiteral("当前机组没有可导入的空货位，请先登记货位"));
        return;
    }

    ToolImportResult result = parseFile(m_filePath);
    if (!result.errors.isEmpty()) {
        QString msg = QStringLiteral("文件校验发现 %1 个问题：\n\n").arg(result.errors.size());
        for (int index = 0; index < qMin(result.errors.size(), 8); ++index) {
            msg += QStringLiteral("  · %1\n").arg(result.errors[index]);
        }
        if (result.errors.size() > 8) {
            msg += QStringLiteral("  ... 还有 %1 条错误\n").arg(result.errors.size() - 8);
        }
        msg += QStringLiteral("\n请修正后重新导入");
        MessageDialog::showError(this, QStringLiteral("校验失败"), msg);
        return;
    }
    if (m_parsedRows.isEmpty()) {
        MessageDialog::showWarning(this, QStringLiteral("提示"), QStringLiteral("未解析到任何有效数据行，请确认文件中至少有一行数据"));
        return;
    }

    QString confirmMsg = QStringLiteral("即将导入 %1 件工具，确认导入？\n\n"
                                        "导入将自动：\n"
                                        "  · 以空军编号建立工具档案\n"
                                        "  · 把所选空货位分配给该工具并置为在库\n"
                                        "  · 空军编号前三位必须与本机组一致")
                             .arg(m_parsedRows.size());
    if (!MessageDialog::showQuestion(this, QStringLiteral("确认导入"), confirmMsg)) return;

    ToolController ctrl;
    int successCount = 0;
    QStringList importErrors;
    for (const auto& row : m_parsedRows) {
        ToolInfo tool;
        tool.toolCode = row.airForceNo;
        tool.toolName = row.toolName;
        tool.spec = row.spec;
        tool.machineGroupId = m_machineGroupId;
        tool.totalQty = 1;
        tool.layer = row.position.section('-', 0, 0);
        tool.position = row.position.section('-', 1, 1);
        int newId = ctrl.importToolToAvailablePosition(tool, row.mappingId);
        if (newId > 0) {
            ++successCount;
        } else {
            importErrors.append(QStringLiteral("第%1行：%2 导入失败（编号重复或货位已被占用）")
                .arg(row.lineNumber).arg(row.airForceNo));
        }
    }

    if (successCount > 0) {
        if (successCount < m_parsedRows.size()) {
            QString msg = QStringLiteral("成功导入 %1/%2 件工具").arg(successCount).arg(m_parsedRows.size());
            if (!importErrors.isEmpty()) {
                msg += QStringLiteral("\n\n失败详情：\n");
                for (int index = 0; index < qMin(importErrors.size(), 5); ++index) {
                    msg += QStringLiteral("  · %1\n").arg(importErrors[index]);
                }
            }
            MessageDialog::showWarning(this, QStringLiteral("部分导入成功"), msg);
        }
        accept();
    } else {
        QString msg = QStringLiteral("共 %1 件全部导入失败：\n\n").arg(importErrors.size());
        for (int index = 0; index < qMin(importErrors.size(), 8); ++index) {
            msg += QStringLiteral("  · %1\n").arg(importErrors[index]);
        }
        MessageDialog::showError(this, QStringLiteral("导入失败"), msg);
    }
}

/**
 * @brief 校验模板表头是否包含四个必需列
 * @param headers 文件首行解析出的表头字段列表
 * @return true=包含全部必需列
 */
bool ToolImportDialog::validateHeaders(const QStringList& headers)
{
    for (const auto& expected : TEMPLATE_HEADERS) {
        if (!headers.contains(expected)) return false;
    }
    return true;
}

/**
 * @brief 校验单行工具导入数据
 * @param row 待校验的导入行，校验通过时回填命中的货位编号
 * @return 空串=校验通过；非空=带行号的具体错误说明
 */
QString ToolImportDialog::validateRow(ToolImportRow& row)
{
    if (row.airForceNo.isEmpty()) {
        return QStringLiteral("第%1行：空军编号不能为空").arg(row.lineNumber);
    }
    const QString groupPrefix = QString::number(m_machineGroupId).rightJustified(3, '0');
    QRegularExpression codePattern(QStringLiteral("^\\d{3}-\\d{2}$"));
    if (!codePattern.match(row.airForceNo).hasMatch()) {
        return QStringLiteral("第%1行：空军编号\"%2\"格式不正确，应为 机组号-序号（如 %3-01）")
            .arg(row.lineNumber).arg(row.airForceNo).arg(groupPrefix);
    }
    if (!row.airForceNo.startsWith(groupPrefix + '-')) {
        return QStringLiteral("第%1行：空军编号\"%2\"前三位应为本机组号 %3")
            .arg(row.lineNumber).arg(row.airForceNo).arg(groupPrefix);
    }
    if (row.toolName.isEmpty()) {
        return QStringLiteral("第%1行：工具名称不能为空").arg(row.lineNumber);
    }
    if (row.position.isEmpty()) {
        return QStringLiteral("第%1行：位置不能为空").arg(row.lineNumber);
    }
    if (!m_availablePositions.contains(row.position)) {
        return QStringLiteral("第%1行：位置\"%2\"不在本机组可选空货位中").arg(row.lineNumber).arg(row.position);
    }
    row.mappingId = m_availablePositions.value(row.position);
    return QString();
}

/**
 * @brief 读取模板文件并逐行校验，合法数据写入 m_parsedRows
 * @param filePath 待读取的文件完整路径
 * @return 导入结果（含成功条数与逐行错误信息）
 */
ToolImportResult ToolImportDialog::parseFile(const QString& filePath)
{
    ToolImportResult result;
    m_parsedRows.clear();

    QFileInfo fi(filePath);
    QString csvFilePath = filePath;
    bool isXlsx = (fi.suffix().toLower() == "xlsx" || fi.suffix().toLower() == "xls");
    if (isXlsx) {
#ifdef Q_OS_WIN
        QString tempCsv;
        if (!convertImportXlsxToCsv(filePath, tempCsv)) {
            result.errors.append(QStringLiteral("无法解析Excel文件，请另存为CSV格式后重试"));
            return result;
        }
        csvFilePath = tempCsv;
#else
        result.errors.append(QStringLiteral("当前系统暂不支持直接导入Excel，请另存为CSV格式后重试"));
        return result;
#endif
    }

    QFile file(csvFilePath);
    if (!file.open(QIODevice::ReadOnly)) {
        result.errors.append(QStringLiteral("无法打开文件：%1").arg(csvFilePath));
        return result;
    }
    QByteArray raw = file.readAll();
    file.close();
    if (isXlsx && csvFilePath != filePath) QFile::remove(csvFilePath);

    QString content;
    if (raw.startsWith("\xEF\xBB\xBF")) {
        content = QString::fromUtf8(raw.mid(3));
    } else if (raw.startsWith("\xFF\xFE")) {
        content = QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.data() + 2), (raw.size() - 2) / 2);
    } else if (raw.startsWith("\xFE\xFF")) {
        QByteArray swapped;
        swapped.resize(raw.size() - 2);
        for (int byteIndex = 2; byteIndex < raw.size(); byteIndex += 2) {
            if (byteIndex + 1 < raw.size()) {
                swapped[byteIndex - 2] = raw[byteIndex + 1];
                swapped[byteIndex - 1] = raw[byteIndex];
            }
        }
        content = QString::fromUtf16(reinterpret_cast<const char16_t*>(swapped.constData()), swapped.size() / 2);
    } else {
        content = QString::fromUtf8(raw);
        if (content.contains(QChar::ReplacementCharacter)) content = QString::fromLocal8Bit(raw);
    }

    QStringList allLines = content.split('\n', Qt::SkipEmptyParts);
    if (allLines.isEmpty()) {
        result.errors.append(QStringLiteral("文件中没有数据"));
        return result;
    }
    QStringList headers = parseImportCsvLine(allLines.first());
    if (!validateHeaders(headers)) {
        result.errors.append(QStringLiteral("模板表头不匹配，期望：%1；实际：%2")
            .arg(TEMPLATE_HEADERS.join("、")).arg(headers.join("、")));
        return result;
    }

    QMap<QString, int> colIndex;
    for (int index = 0; index < headers.size(); ++index) {
        colIndex[headers[index].trimmed()] = index;
    }

    QStringList usedPositions;
    for (int lineIdx = 1; lineIdx < allLines.size(); ++lineIdx) {
        const QString& line = allLines[lineIdx];
        if (line.trimmed().isEmpty()) continue;
        QStringList fields = parseImportCsvLine(line);
        if (fields.size() < TEMPLATE_HEADERS.size()) continue;
        bool hasContent = false;
        for (const auto& field : fields) {
            if (!field.trimmed().isEmpty()) { hasContent = true; break; }
        }
        if (!hasContent) continue;

        ToolImportRow row;
        row.lineNumber = lineIdx + 1;
        row.airForceNo = fields.value(colIndex.value(QStringLiteral("空军编号"), 0)).trimmed();
        row.toolName   = fields.value(colIndex.value(QStringLiteral("工具名称"), 1)).trimmed();
        row.spec       = fields.value(colIndex.value(QStringLiteral("型号"), 2)).trimmed();
        row.position   = fields.value(colIndex.value(QStringLiteral("位置"), 3)).trimmed();

        QString err = validateRow(row);
        if (!err.isEmpty()) {
            result.errors.append(err);
            ++result.failCount;
            continue;
        }
        if (usedPositions.contains(row.position)) {
            result.errors.append(QStringLiteral("第%1行：位置\"%2\"与前面行重复").arg(row.lineNumber).arg(row.position));
            ++result.failCount;
            continue;
        }
        usedPositions.append(row.position);
        m_parsedRows.append(row);
    }
    return result;
}

/**
 * @brief 关闭对话框
 */
void ToolImportDialog::onCancel()
{
    reject();
}
