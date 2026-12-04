/**
 * @file BatchImportDialog.cpp
 * @brief 批量导入用户对话框实现 — 继承BaseDialog圆角风格
 * @author 袁燕
 * @date 2026-06-26
 */
#include "BatchImportDialog.h"
#include "controller/UserController.h"
#include "components/MessageDialog.h"
#include "utils/StyleHelper.h"
#include "utils/LayoutHelper.h"
#include "db/UserDAO.h"
#include "common/DatabaseManager.h"
#include "common/Constants.h"
#include "common/DiskSpaceGuard.h"  // 模板下载前磁盘容量保护
#include "common/UserInputValidator.h"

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
#include <QTemporaryFile>
#include <QFrame>

// ── 前置工具函数：CSV行解析（处理逗号分隔和引号包裹）──
static QStringList parseCsvLine(const QString& line)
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
        } else {
            if (ch == '"') {
                inQuotes = true;
            } else if (ch == ',' || ch == '\t') {
                fields.append(field.trimmed());
                field.clear();
            } else {
                field += ch;
            }
        }
    }
    fields.append(field.trimmed());
    return fields;
}

// ── CSV字段转义 ──
static QString csvEscape(const QString& field)
{
    if (field.contains(',') || field.contains('"') || field.contains('\n')) {
        QString escaped = field;
        escaped.replace('"', "\"\"");
        return '"' + escaped + '"';
    }
    return field;
}

// ── Windows PowerShell 将 xlsx 转为 CSV ──
#ifdef Q_OS_WIN
static bool convertXlsxToCsv(const QString& xlsxPath, QString& csvPath)
{
    QTemporaryFile tmpFile(QDir::tempPath() + "/smartcabinet_import_XXXXXX.csv");
    tmpFile.setAutoRemove(false);
    if (!tmpFile.open()) return false;
    csvPath = tmpFile.fileName();
    tmpFile.close();

    QString psScript = QString(
        "$excel = New-Object -ComObject Excel.Application;"
        "$excel.Visible = $false;"
        "$excel.DisplayAlerts = $false;"
        "try {"
        "  $wb = $excel.Workbooks.Open('%1');"
        "  $wb.SaveAs('%2', 6);"
        "  $wb.Close();"
        "  $success = $true;"
        "} catch {"
        "  $success = $false;"
        "} finally {"
        "  $excel.Quit();"
        "  [System.Runtime.Interopservices.Marshal]::ReleaseComObject($excel) | Out-Null;"
        "  if ($success) { exit 0 } else { exit 1 }"
        "}"
    ).arg(QDir::toNativeSeparators(xlsxPath), QDir::toNativeSeparators(csvPath));

    QProcess ps;
    ps.start("powershell", {"-NoProfile", "-ExecutionPolicy", "Bypass", "-Command", psScript});
    ps.waitForFinished(30000);

    if (ps.exitCode() != 0 || !QFile::exists(csvPath)) {
        return false;
    }
    return true;
}
#endif

// 模板必需表头（姓名、角色）；状态列仅用于兼容旧模板
const QStringList BatchImportDialog::TEMPLATE_HEADERS = {
    QStringLiteral("姓名"),
    QStringLiteral("角色")
};

const QMap<QString, QString> BatchImportDialog::ROLE_MAP = {
    {QStringLiteral("管理员"),   SC::ROLE_ADMIN},
    {QStringLiteral("普通用户"), SC::ROLE_USER}
};

const QMap<QString, QString> BatchImportDialog::STATUS_MAP = {
    {QStringLiteral("启用"), SC::USER_ACTIVE},
    {QStringLiteral("禁用"), SC::USER_DISABLED}
};

/**
 * @brief 构造函数，初始化 BatchImportDialog 对象并连接信号槽
 * @param parent 父对象指针，作为 Qt 对象树父节点接管所有权
 */
BatchImportDialog::BatchImportDialog(QWidget* parent)
    : BaseDialog(parent, 520)
{
    setDialogTitle(QStringLiteral("批量导入用户"));
    setupContent();
    // 调整窗口高度以适应内容
    adjustSize();
    setMinimumHeight(460);
    setMaximumHeight(560);
}

/**
 * @brief 初始化内容
 */
void BatchImportDialog::setupContent()
{
    auto* cl = contentLayout();

    // ── 步骤1：下载模板 ──
    auto* step1Label = new QLabel(QStringLiteral("步骤一：下载Excel模板"));
    step1Label->setStyleSheet(StyleHelper::labelText());
    cl->addWidget(step1Label);

    auto* step1Hint = new QLabel(QStringLiteral("请先下载模板，按格式填写人员信息后保存。\n支持 Excel / WPS 打开编辑，保存为 .xlsx 或 .csv 格式均可。"));
    step1Hint->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#888;background:transparent;padding-bottom:2px;");
    step1Hint->setWordWrap(true);
    cl->addWidget(step1Hint);

    auto* downloadBtn = new QPushButton(QStringLiteral("  下载Excel模板"));
    downloadBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    downloadBtn->setCursor(Qt::PointingHandCursor);
    downloadBtn->setStyleSheet(
        "QPushButton{background:#e8f5e9;color:#2e7d32;border:2px solid #4caf50;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:hover{background:#c8e6c9;}"
        "QPushButton:pressed{}"
    );
    connect(downloadBtn, &QPushButton::clicked, this, &BatchImportDialog::onDownloadTemplate);
    cl->addWidget(downloadBtn);

    // ── 分隔线 ──
    auto* sep = new QFrame();
    sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet("background:#eef0f3;max-height:1px;margin:4px 0;");
    cl->addWidget(sep);

    // ── 步骤2：上传文件 ──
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
    connect(selectFileBtn, &QPushButton::clicked, this, &BatchImportDialog::onSelectFile);

    fileRow->addWidget(m_filePathEdit, 1);
    fileRow->addWidget(selectFileBtn);
    cl->addLayout(fileRow);

    m_fileStatusLabel = new QLabel();
    m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontCaption) + ";color:#999;background:transparent;");
    m_fileStatusLabel->setWordWrap(true);
    cl->addWidget(m_fileStatusLabel);

    // ── 底部按钮（通过 BaseDialog::buttonLayout() 添加） ──
    auto* bl = buttonLayout();
    // 清空 stretch
    LayoutHelper::clearItems(bl);
    bl->addStretch();

    m_cancelBtn = new QPushButton(QStringLiteral("取消"));
    m_cancelBtn->setMinimumHeight(StyleHelper::Token::ControlHeightTouch);
    m_cancelBtn->setMinimumWidth(110);
    m_cancelBtn->setCursor(Qt::PointingHandCursor);
    m_cancelBtn->setStyleSheet(
        "QPushButton{background:#fff;color:#666;border:2px solid #ddd;border-radius:12px;"
        "" + StyleHelper::fontSize(StyleHelper::Token::FontLabel) + ";font-weight:600;}"
        "QPushButton:hover{background:#f5f5f5;}"
    );
    connect(m_cancelBtn, &QPushButton::clicked, this, &BatchImportDialog::onCancel);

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
    connect(m_confirmBtn, &QPushButton::clicked, this, &BatchImportDialog::onConfirm);

    bl->addWidget(m_cancelBtn);
    bl->addWidget(m_confirmBtn);
}

/**
 * @brief BatchImportDialog::onDownloadTemplate 的业务实现
 */
void BatchImportDialog::onDownloadTemplate()
{
    QString defaultPath = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation)
                          + "/用户导入模板.csv";

    QString filePath = QFileDialog::getSaveFileName(
        this,
        QStringLiteral("保存导入模板"),
        defaultPath,
        QStringLiteral("CSV文件 (*.csv);;所有文件 (*.*)")
    );

    if (filePath.isEmpty()) return;

    if (generateTemplate(filePath)) {
        m_fileStatusLabel->setStyleSheet("" + StyleHelper::fontSize(StyleHelper::Token::FontSmall) + ";color:#2e7d32;font-weight:600;background:transparent;");
        m_fileStatusLabel->setText(QStringLiteral("模板已下载到：%1\n(可用Excel/WPS打开编辑，编辑后保存为.xlsx或.csv均可导入)")
            .arg(filePath));

        m_filePathEdit->setText(filePath);
        m_filePath = filePath;
        m_confirmBtn->setEnabled(true);

#ifdef Q_OS_WIN
        QProcess::startDetached("explorer", {"/select,", QDir::toNativeSeparators(filePath)});
#else
        QProcess::startDetached("xdg-open", {filePath});
#endif
    } else {
        MessageDialog::showError(this, QStringLiteral("错误"),
            QStringLiteral("模板生成失败，请确认文件未被 Excel/WPS 打开，或更换保存位置后重试"));
    }
}

/**
 * @brief 生成导入模板文件；同名文件被 Excel/WPS 占用时自动改用带序号的文件名
 * @param filePath 模板保存路径，成功时回写实际写入的路径
 * @return true=生成成功；false=所有候选路径均无法写入
 */
bool BatchImportDialog::generateTemplate(QString& filePath)
{
    // 磁盘容量保护：可用比例不足时先静默清理最旧的导入模板文件，用户无感知
    DiskGuard::ensureFreePercentForFile(filePath, { QStringLiteral("用户导入模板*.csv") });

    const QFileInfo targetInfo(filePath);
    const QString suffix = targetInfo.suffix().isEmpty()
        ? QStringLiteral("csv") : targetInfo.suffix();
    const QString directory = targetInfo.absolutePath();
    const QString baseName = targetInfo.completeBaseName();

    for (int attempt = 0; attempt < 3; ++attempt) {
        QString candidate = filePath;
        if (attempt > 0) {
            candidate = directory + "/" + baseName + "_" + QString::number(attempt) + "." + suffix;
        }

        QFile file(candidate);
        // 直接以 UTF-8 字节流写入：QTextStream 在中文 Windows 默认 GBK，会产生非 UTF-8 文件
        if (!file.open(QIODevice::WriteOnly)) {
            qWarning() << "[BatchImportDialog] 模板写入失败:" << candidate << file.errorString();
            continue;
        }

        // UTF-8 BOM
        file.write("\xEF\xBB\xBF");

        QStringList escapedHeaders;
        for (const auto& header : TEMPLATE_HEADERS) {
            escapedHeaders.append(csvEscape(header));
        }
        file.write((escapedHeaders.join(",") + "\n").toUtf8());

        // 生成5行示例数据：姓名/角色，用户可直接修改或删除示例行
        QStringList exampleNames = {
            QStringLiteral("张三"), QStringLiteral("李四"), QStringLiteral("王五"),
            QStringLiteral("赵六"), QStringLiteral("钱七")
        };
        for (int index = 0; index < 5; ++index) {
            file.write((csvEscape(exampleNames[index]) + ","
                + csvEscape(QStringLiteral("普通用户")) + "\n").toUtf8());
        }

        file.close();
        filePath = candidate;
        return true;
    }
    return false;
}

/**
 * @brief 处理文件
 */
void BatchImportDialog::onSelectFile()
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

    m_confirmBtn->setEnabled(true);
}

/**
 * @brief 处理确认
 */
void BatchImportDialog::onConfirm()
{
    if (m_filePath.isEmpty()) {
        MessageDialog::showWarning(this, QStringLiteral("提示"), QStringLiteral("请先选择要导入的文件"));
        return;
    }

    if (!QFile::exists(m_filePath)) {
        MessageDialog::showError(this, QStringLiteral("错误"), QStringLiteral("文件不存在，请重新选择"));
        return;
    }

    ImportResult result = parseExcel(m_filePath);

    if (!result.errors.isEmpty()) {
        QString errorMsg = QStringLiteral("文件校验发现 %1 个问题：\n\n").arg(result.errors.size());
        int showCount = qMin(result.errors.size(), 8);
        for (int index = 0; index < showCount; ++index) {
            errorMsg += QStringLiteral("  · %1\n").arg(result.errors[index]);
        }
        if (result.errors.size() > 8) {
            errorMsg += QStringLiteral("  ... 还有 %1 条错误\n").arg(result.errors.size() - 8);
        }
        errorMsg += QStringLiteral("\n请修正后重新导入");
        MessageDialog::showError(this, QStringLiteral("校验失败"), errorMsg);
        return;
    }

    if (m_parsedRows.isEmpty()) {
        MessageDialog::showWarning(this, QStringLiteral("提示"),
            QStringLiteral("未解析到任何有效数据行。请确认文件中至少有一行数据（不含表头）"));
        return;
    }

    QString confirmMsg = QStringLiteral("即将导入 %1 条用户数据，确认导入？\n\n"
                                        "导入将自动：\n"
                                        "  · 以姓名作为登录账号\n"
                                        "  · 默认密码为 %2\n"
                                        "  · 自动创建系统账户")
                             .arg(m_parsedRows.size()).arg(SC::DEFAULT_INIT_PASSWORD);

    if (!MessageDialog::showQuestion(this, QStringLiteral("确认导入"), confirmMsg)) {
        return;
    }

    UserController ctrl;
    int successCount = 0;
    QStringList importErrors;

    // 批量导入前先查询数据库中已存在的姓名，用于准确提示
    // 禁用账户同样占用姓名；注销账户不占用，口径与 findUserByRealName 一致
    QStringList existingNames;
    UserController::PageResult allUsers = ctrl.getUserList(1, SC::PAGE_SIZE_UNLIMITED);
    for (const auto& existingUser : allUsers.list) {
        if (existingUser.status == SC::USER_DELETED) {
            continue;
        }
        existingNames.append(existingUser.realName.trimmed());
    }

    for (const auto& row : m_parsedRows) {
        // 姓名不可重复（数据库+同批次）
        if (existingNames.contains(row.realName)) {
            importErrors.append(QStringLiteral("第%1行：%2 导入失败（姓名已存在）")
                .arg(row.lineNumber).arg(row.realName));
            continue;
        }

        User newUser;
        newUser.username   = row.realName;
        newUser.realName   = row.realName;
        newUser.role       = ROLE_MAP.value(row.role, SC::ROLE_USER);
        newUser.status     = STATUS_MAP.value(row.status, SC::USER_ACTIVE);

        int newId = ctrl.createUser(newUser, SC::DEFAULT_INIT_PASSWORD);
        if (newId > 0) {
            successCount++;
            existingNames.append(row.realName);
        } else {
            importErrors.append(QStringLiteral("第%1行：%2 导入失败（姓名可能已存在，或数据库写入异常）")
                .arg(row.lineNumber).arg(row.realName));
        }
    }

    // 注意：不在onConfirm中弹出MessageDialog（嵌套事件循环干扰accept）
    // 直接关闭对话框，结果消息由父页面处理
    if (successCount > 0) {
        // 部分成功或全部成功：关闭对话框，父页面UserManagementPage通过refresh()刷新列表
        if (successCount < m_parsedRows.size()) {
            // 部分失败，但在accept()前弹窗告知（非嵌套，不影响accept）
            QString partialMsg = QStringLiteral("成功导入 %1/%2 条用户").arg(successCount).arg(m_parsedRows.size());
            if (!importErrors.isEmpty()) {
                partialMsg += QStringLiteral("\n\n失败详情：\n");
                for (int index = 0; index < qMin(importErrors.size(), 5); ++index) {
                    partialMsg += QStringLiteral("  · %1\n").arg(importErrors[index]);
                }
                if (importErrors.size() > 5)
                    partialMsg += QStringLiteral("  ... 还有 %1 条错误\n").arg(importErrors.size() - 5);
            }
            MessageDialog::showWarning(this, QStringLiteral("部分导入成功"), partialMsg);
        }
        accept();
    } else {
        // 全部失败：显示具体错误原因并保持对话框打开
        QString errorMsg;
        if (!importErrors.isEmpty()) {
            errorMsg = QStringLiteral("共 %1 条全部导入失败：\n\n").arg(importErrors.size());
            for (int index = 0; index < qMin(importErrors.size(), 8); ++index) {
                errorMsg += QStringLiteral("  · %1\n").arg(importErrors[index]);
            }
            if (importErrors.size() > 8)
                errorMsg += QStringLiteral("  ... 还有 %1 条错误\n").arg(importErrors.size() - 8);
        } else {
            errorMsg = QStringLiteral("所有数据导入失败，请检查姓名是否重复或数据格式是否正确");
        }
        errorMsg += QStringLiteral("\n提示：请确认姓名未被占用，角色填写\"管理员\"或\"普通用户\"");
        MessageDialog::showError(this, QStringLiteral("导入失败"), errorMsg);
    }
}

/**
 * @brief 处理取消
 */
void BatchImportDialog::onCancel()
{
    reject();
}

/**
 * @brief 校验文件表头是否包含姓名与角色两列
 * @param headers 文件首行解析出的表头字段列表
 * @return true=包含全部必需列；false=缺少必需列
 */
bool BatchImportDialog::validateHeaders(const QStringList& headers)
{
    if (headers.size() < TEMPLATE_HEADERS.size()) {
        return false;
    }
    for (const auto& expected : TEMPLATE_HEADERS) {
        bool found = false;
        for (const auto& actual : headers) {
            if (actual.trimmed() == expected) {
                found = true;
                break;
            }
        }
        if (!found) return false;
    }
    return true;
}

/**
 * @brief 校验单行导入数据的姓名、角色与状态是否合法
 * @param row 待校验的导入行（含姓名、角色、状态和文件行号）
 * @return 空串=校验通过；非空=带行号的具体错误说明
 */
QString BatchImportDialog::validateRow(const ImportRow& row)
{
    if (row.realName.isEmpty()) {
        return QStringLiteral("第%1行：姓名不能为空").arg(row.lineNumber);
    }
    if (!common::isValidName(row.realName.trimmed())) {
        return QStringLiteral("第%1行：%2").arg(row.lineNumber).arg(common::nameInvalidText());
    }
    if (!ROLE_MAP.contains(row.role)) {
        return QStringLiteral("第%1行：角色\"%2\"不合法，请填写\"管理员\"或\"普通用户\"")
            .arg(row.lineNumber).arg(row.role);
    }
    if (!row.status.isEmpty() && !STATUS_MAP.contains(row.status)) {
        return QStringLiteral("第%1行：状态\"%2\"不合法，请填写\"启用\"或\"禁用\"")
            .arg(row.lineNumber).arg(row.status);
    }
    return QString();
}

/**
 * @brief 读取模板文件并逐行校验，合法数据写入 m_parsedRows
 * @param filePath 待读取的文件完整路径
 * @return 导入结果（含成功条数、失败条数与逐行错误信息）
 */
ImportResult BatchImportDialog::parseExcel(const QString& filePath)
{
    ImportResult result;
    m_parsedRows.clear();

    QFileInfo fi(filePath);
    QString suffix = fi.suffix().toLower();
    bool isXlsx = (suffix == "xlsx" || suffix == "xls");

    QString csvFilePath = filePath;

    if (isXlsx) {
#ifdef Q_OS_WIN
        QString tempCsv;
        if (convertXlsxToCsv(filePath, tempCsv)) {
            csvFilePath = tempCsv;
        } else {
            result.errors.append(QStringLiteral("无法解析Excel文件。请确认：\n"
                "  1. 已安装Microsoft Excel或WPS\n"
                "  2. 文件未被其他程序占用\n"
                "  或者将文件另存为CSV格式后重新导入"));
            return result;
        }
#else
        result.errors.append(QStringLiteral("Linux/麒麟系统暂不支持直接导入.xlsx文件，请将文件另存为CSV格式后重新导入"));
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

    // 注意：Excel COM SaveAs(6)=xlCSV 产生的是系统区域编码(中文GBK)
    // 优先检测BOM，无BOM则尝试UTF-8，失败则回退GBK
    QString content;
    if (raw.startsWith("\xEF\xBB\xBF")) {
        // UTF-8 BOM
        content = QString::fromUtf8(raw.mid(3));
    } else if (raw.startsWith("\xFF\xFE")) {
        // UTF-16 LE BOM
        content = QString::fromUtf16(reinterpret_cast<const char16_t*>(raw.data() + 2), (raw.size() - 2) / 2);
    } else if (raw.startsWith("\xFE\xFF")) {
        // UTF-16 BE BOM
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
        // 无BOM：先尝试UTF-8，失败则按本地编码(GBK)解码
        content = QString::fromUtf8(raw);
        // 如果UTF-8解码后包含替换字符(U+FFFD)，说明不是有效UTF-8，回退GBK
        if (content.contains(QChar::ReplacementCharacter)) {
            content = QString::fromLocal8Bit(raw);
        }
    }

    QStringList allLines = content.split('\n', Qt::SkipEmptyParts);
    if (allLines.isEmpty()) {
        result.errors.append(QStringLiteral("文件中没有数据"));
        if (isXlsx && csvFilePath != filePath) QFile::remove(csvFilePath);
        return result;
    }

    QStringList headers = parseCsvLine(allLines.first());

    if (!validateHeaders(headers)) {
        QString expected = TEMPLATE_HEADERS.join("、");
        QString actual = headers.join("、");
        result.errors.append(QStringLiteral("模板表头不匹配！\n  期望：%1\n  实际：%2\n\n请使用下载的模板格式，确保表头列名完全一致")
            .arg(expected, actual));
        if (isXlsx && csvFilePath != filePath) QFile::remove(csvFilePath);
        return result;
    }

    QMap<QString, int> colIndex;
    for (int columnIndex = 0; columnIndex < headers.size(); ++columnIndex) {
        colIndex[headers[columnIndex].trimmed()] = columnIndex;
    }

    for (int lineIdx = 1; lineIdx < allLines.size(); ++lineIdx) {
        const QString& line = allLines[lineIdx];
        if (line.trimmed().isEmpty()) continue;

        QStringList fields = parseCsvLine(line);
        if (fields.size() < TEMPLATE_HEADERS.size()) {
            result.errors.append(QStringLiteral("第%1行：列数不足，请检查引号是否成对、姓名与角色是否填写")
                .arg(lineIdx + 1));
            result.failCount++;
            continue;
        }

        ImportRow row;
        row.lineNumber = lineIdx + 1;
        row.realName   = fields.value(colIndex.value(QStringLiteral("姓名"), 0)).trimmed();
        row.role       = fields.value(colIndex.value(QStringLiteral("角色"), 1)).trimmed();
        // 状态列在模板中可省略，未填写时按启用处理
        row.status     = fields.value(colIndex.value(QStringLiteral("状态"), 2), "启用").trimmed();

        QString err = validateRow(row);
        if (!err.isEmpty()) {
            result.errors.append(err);
            result.failCount++;
            continue;
        }

        m_parsedRows.append(row);
    }

    result.successCount = m_parsedRows.size();

    if (isXlsx && csvFilePath != filePath) {
        QFile::remove(csvFilePath);
    }

    return result;
}
