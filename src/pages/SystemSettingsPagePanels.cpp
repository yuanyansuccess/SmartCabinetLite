/**
 * @file SystemSettingsPagePanels.cpp
 * @brief 系统设置页 - 六项设置平铺面板的界面构建
 * @author 袁燕
 *
 * 本文件集中构建设置面板：逾期告警阈值、无操作自动退出、屏幕亮度、
 * 自动备份、备份周期(每N天)、备份存储路径。数值项使用只读输入框，
 * 由主文件安装的事件过滤器弹出数字键盘录入。
 */
#include "SystemSettingsPage.h"
#include "utils/StyleHelper.h"
#include "components/FormFactory.h"
#include "common/Constants.h"
#include <QFileDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFormLayout>
#include <QFrame>
#include <QScrollBar>

/**
 * @brief 创建只读数值输入框：显示当前整数值，点击由事件过滤器弹出数字键盘
 * @param initialValue 输入框初始数值
 * @return 已配置样式的只读输入框，由调用方加入布局
 */
static QLineEdit* createNumberEdit(int initialValue) {
    auto* edit = new QLineEdit(QString::number(initialValue));
    edit->setReadOnly(true);
    // 数值左对齐并与其它字段的控件左边缘保持同一条竖线
    edit->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    edit->setTextMargins(12, 0, 0, 0);
    edit->setCursor(Qt::PointingHandCursor);
    edit->setStyleSheet(StyleHelper::settingLineEdit());
    edit->setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    edit->setFixedWidth(200);
    return edit;
}

/**
 * @brief 创建表单标签：固定宽度并左对齐，使标签列左边缘对齐到同一条竖线
 * @param text 标签文字
 * @return 已配置对齐的标签
 */
static QLabel* createFormLabel(const QString& text) {
    auto* label = FormFactory::formLabel(text, 36, 190);
    label->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return label;
}

/**
 * @brief 把控件包进统一宽度的字段容器，保证六行输入的左边缘对齐
 * @param content 要放入字段区的控件
 * @return 宽度固定的字段容器
 */
static QWidget* createFieldCell(QWidget* content) {
    auto* cell = new QWidget();
    cell->setStyleSheet("background:transparent;");
    cell->setFixedWidth(460);
    auto* cellLayout = new QHBoxLayout(cell);
    cellLayout->setContentsMargins(0, 0, 0, 0);
    cellLayout->setSpacing(8);
    cellLayout->addWidget(content);
    cellLayout->addStretch();
    return cell;
}

/**
 * @brief 构建统一设置面板：六个设置项一次呈现，不再分页切换
 * @return 构建好的面板控件，由调用方放入滚动区域
 */
QWidget* SystemSettingsPage::createSettingsPanel() {
    auto* panel = new QFrame();
    panel->setObjectName("settingsPanel");
    panel->setStyleSheet("QFrame#settingsPanel{background:white;border-radius:12px;border:none;}");
    auto* layout = new QVBoxLayout(panel);
    layout->setSpacing(6);
    layout->setContentsMargins(20, 12, 20, 12);

    auto* titleRow = new QHBoxLayout();
    auto* title = new QLabel(QStringLiteral("系统设置"));
    title->setStyleSheet(StyleHelper::sectionTitle());
    titleRow->addWidget(title);
    titleRow->addStretch();

    m_saveAllBtn = new QPushButton(QStringLiteral("保存全部设置"));
    m_saveAllBtn->setStyleSheet(
        "QPushButton{background:#4da3ff;color:#fff;border:none;border-radius:10px;"
        "padding:10px 22px;" + StyleHelper::fontSize(StyleHelper::Token::FontBody) + ";font-weight:700;}"
        "QPushButton:hover{background:#3d8ae0;}"
        "QPushButton:pressed{background:#2e7bd6;}"
    );
    m_saveAllBtn->setCursor(Qt::PointingHandCursor);
    m_saveAllBtn->setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    connect(m_saveAllBtn, &QPushButton::clicked, this, &SystemSettingsPage::onSaveAll);
    titleRow->addWidget(m_saveAllBtn);
    layout->addLayout(titleRow);
    auto* sep = new QFrame(); sep->setFrameShape(QFrame::HLine);
    sep->setStyleSheet(StyleHelper::separatorLine());
    layout->addWidget(sep);

    auto* form = new QFormLayout();
    form->setSpacing(10);
    form->setContentsMargins(0, 0, 0, 0);
    form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    form->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    m_overdueEdit = createNumberEdit(SC::ALERT_OVERDUE_HOURS);
    m_overdueEdit->installEventFilter(this);
    form->addRow(createFormLabel(QStringLiteral("逾期告警阈值（小时）")),
                 createFieldCell(m_overdueEdit));

    m_idleLogoutEdit = createNumberEdit(SC::IDLE_LOGOUT_MINUTES);
    m_idleLogoutEdit->installEventFilter(this);
    form->addRow(createFormLabel(QStringLiteral("无操作自动退出（分钟）")),
                 createFieldCell(m_idleLogoutEdit));

    m_brightnessEdit = createNumberEdit(SC::BORROW_BRIGHTNESS);
    m_brightnessEdit->installEventFilter(this);
    form->addRow(createFormLabel(QStringLiteral("屏幕亮度（%）")),
                 createFieldCell(m_brightnessEdit));

    m_autoBackupCheck = FormFactory::toggle(true);
    m_manualBackupBtn = new QPushButton(QStringLiteral("手动备份"));
    m_manualBackupBtn->setStyleSheet(StyleHelper::settingSaveBtn());
    m_manualBackupBtn->setCursor(Qt::PointingHandCursor);
    m_manualBackupBtn->setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    m_manualBackupBtn->setMinimumWidth(120);
    connect(m_manualBackupBtn, &QPushButton::clicked, this, &SystemSettingsPage::onManualBackupClicked);
    auto* autoBackupWidget = new QWidget();
    autoBackupWidget->setStyleSheet("background:transparent;");
    auto* autoBackupLayout = new QHBoxLayout(autoBackupWidget);
    autoBackupLayout->setContentsMargins(0, 0, 0, 0);
    autoBackupLayout->setSpacing(12);
    autoBackupLayout->addWidget(m_autoBackupCheck);
    autoBackupLayout->addWidget(m_manualBackupBtn);
    form->addRow(createFormLabel(QStringLiteral("自动备份")),
                 createFieldCell(autoBackupWidget));

    m_backupPeriodEdit = createNumberEdit(SC::BACKUP_PERIOD);
    m_backupPeriodEdit->installEventFilter(this);
    form->addRow(createFormLabel(QStringLiteral("备份周期（天）")),
                 createFieldCell(m_backupPeriodEdit));

    // 备份存储路径：只读输入框 + 浏览按钮选择目录，避免触屏手输长路径
    m_backupPathEdit = new QLineEdit(SC::defaultBackupPath());
    m_backupPathEdit->setReadOnly(true);
    m_backupPathEdit->setStyleSheet(StyleHelper::settingLineEdit());
    m_backupPathEdit->setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    m_backupPathEdit->setFixedWidth(320);
    auto* browseBtn = new QPushButton(QStringLiteral("浏览…"));
    browseBtn->setStyleSheet(StyleHelper::settingSaveBtn());
    browseBtn->setCursor(Qt::PointingHandCursor);
    browseBtn->setFixedHeight(StyleHelper::Token::ControlHeightTouch);
    browseBtn->setMinimumWidth(100);
    // 麒麟/精简窗口管理器下原生对话框可能不显示，强制使用 Qt 自绘对话框
    connect(browseBtn, &QPushButton::clicked, this, [this]() {
        const QString chosen = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择备份存储目录"), m_backupPathEdit->text(),
            QFileDialog::ShowDirsOnly | QFileDialog::DontUseNativeDialog);
        if (!chosen.isEmpty()) m_backupPathEdit->setText(chosen);
    });
    auto* pathWidget = new QWidget();
    pathWidget->setStyleSheet("background:transparent;");
    auto* pathLayout = new QHBoxLayout(pathWidget);
    pathLayout->setContentsMargins(0, 0, 0, 0);
    pathLayout->setSpacing(8);
    pathLayout->addWidget(m_backupPathEdit);
    pathLayout->addWidget(browseBtn);
    pathLayout->addStretch();
    form->addRow(createFormLabel(QStringLiteral("备份存储路径")),
                 createFieldCell(pathWidget));

    layout->addLayout(form);
    layout->addStretch();
    return panel;
}
