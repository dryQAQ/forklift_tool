#include "forklift_nav_deploy/ui/editor_protocol_host.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSizePolicy>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QVBoxLayout>

#include <string>

#include <ros/ros.h>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/version.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/editor_mode_widget.h"
#include "forklift_nav_deploy/ui/json_editor_widget.h"

namespace forklift_nav {

namespace {

/** 去掉行首的 “//” 注释符号（可连续多个），保留其余文本（含首尾空格）。 */
QString stripCommentPrefix(const QString& line) {
    QString text = line;
    while (text.endsWith(QLatin1Char('\r')) || text.endsWith(QLatin1Char('\n'))) text.chop(1);
    int start = 0;
    while (start < text.size() && text.at(start).isSpace() && text.at(start) != QLatin1Char('\n'))
        ++start;
    text = text.mid(start);
    if (text.startsWith(QLatin1Char('/'))) {
        int index = 0;
        while (index < text.size() && text.at(index) == QLatin1Char('/')) ++index;
        text = text.mid(index);
        // 注释符后最多去掉一个分隔空格，其余空格作为缩进/正文保留。
        if (text.startsWith(QLatin1Char(' ')) || text.startsWith(QLatin1Char('\t')))
            text.remove(0, 1);
    }
    return text;
}

struct ParsedHistoryLine {
    int indent = 0;  // 前导空格缩进层级，每 2 个空格为一级
    QString text;    // 去掉注释符后的内容，保留正文中的空格
};

/** 解析一行改动历史：允许行首缩进空格，行内空格原样保留。 */
ParsedHistoryLine parseHistoryLine(const QString& line) {
    ParsedHistoryLine parsed;
    const QString text = stripCommentPrefix(line);
    int spaces = 0;
    int index = 0;
    while (index < text.size() && (text.at(index) == QLatin1Char(' ') ||
                                   text.at(index) == QLatin1Char('\t'))) {
        spaces += text.at(index) == QLatin1Char('\t') ? 4 : 1;
        ++index;
    }
    parsed.indent = spaces / 2;
    QString body = text.mid(index);
    while (body.endsWith(QLatin1Char(' ')) || body.endsWith(QLatin1Char('\t'))) body.chop(1);
    parsed.text = body;
    return parsed;
}

/** 标记行规范化：去掉注释符、空行和两侧的 “=” 装饰后用于精确匹配 BEGIN/END。 */
QString normalizeMarkerLine(const QString& line) {
    QString text = stripCommentPrefix(line).trimmed();
    while (text.startsWith(QLatin1Char('='))) text.remove(0, 1);
    while (text.endsWith(QLatin1Char('='))) text.chop(1);
    return text.trimmed();
}

struct VersionHelpContent {
    QString version;
    QString html;
};

/** 把 version.h 中 BEGIN/END 之间的改动历史转换为适合 QTextBrowser 的 HTML。 */
QString renderVersionHistoryHtml(const QStringList& historyLines) {
    static const QRegularExpression orderedPattern(
        QStringLiteral("^(\\d+[.、)）])\\s*(.*)$"));
    QString html;
    html += QStringLiteral(
        "<div style=\"color:#e8e8e8; font-size:13px; line-height:1.55;\">");
    bool hasContent = false;
    for (const QString& rawLine : historyLines) {
        const ParsedHistoryLine parsed = parseHistoryLine(rawLine);
        const QString& text = parsed.text;
        if (text.trimmed().isEmpty()) continue;
        hasContent = true;
        const int indent = parsed.indent;
        const int marginLeft = 14 + indent * 18;
        const QString spaceStyle = QStringLiteral("white-space:pre-wrap;");
        if (text.startsWith(QStringLiteral("##"))) {
            QString title = text;
            while (title.startsWith(QLatin1Char('#'))) title.remove(0, 1);
            html += QStringLiteral(
                        "<div style=\"margin-top:12px; margin-bottom:4px; margin-left:%1px; "
                        "font-size:15px; font-weight:700; color:#9fd3a8; %3\">%2</div>")
                        .arg(QString::number(indent * 18), title.trimmed().toHtmlEscaped(),
                             spaceStyle);
            continue;
        }
        if (text.startsWith(QStringLiteral("- ")) || text.startsWith(QStringLiteral("* ")) ||
            text.startsWith(QStringLiteral("+ ")) || text.startsWith(QStringLiteral("• "))) {
            html += QStringLiteral(
                        "<div style=\"margin:2px 0 2px %1px; %3\">• %2</div>")
                        .arg(QString::number(marginLeft), text.mid(2).toHtmlEscaped(),
                             spaceStyle);
            continue;
        }
        const QRegularExpressionMatch ordered = orderedPattern.match(text);
        if (ordered.hasMatch()) {
            html += QStringLiteral(
                        "<div style=\"margin:2px 0 2px %1px; %4\">%2 %3</div>")
                        .arg(QString::number(marginLeft), ordered.captured(1).toHtmlEscaped(),
                             ordered.captured(2).toHtmlEscaped(), spaceStyle);
            continue;
        }
        html += QStringLiteral("<div style=\"margin:2px 0 2px %1px; %3\">%2</div>")
                    .arg(QString::number(indent == 0 ? 0 : marginLeft), text.toHtmlEscaped(),
                         spaceStyle);
    }
    if (!hasContent) {
        html += QStringLiteral(
            "<div style=\"color:#a0a0a0;\">version.h 中暂无改动历史内容。</div>");
    }
    html += QStringLiteral("</div>");
    return html;
}

/**
 * @brief 根据传入的版本号与改动历史文本构建弹窗内容（不再读取文件）。
 * @param version           版本号，来自 FORKLIFT_NAV_DEPLOY_VERSION
 * @param historyText       改动历史原文，来自 kForkliftNavDeployVersionHistory
 */
VersionHelpContent buildVersionHelpContent(const QString& version,
                                           const QString& historyText) {
    VersionHelpContent content;
    content.version = version.trimmed().isEmpty() ? QStringLiteral("未标注") : version.trimmed();
    const QStringList lines = historyText.split(QLatin1Char('\n'));
    // 若调用方传入的内容仍带有 BEGIN/END 标记，则只取标记之间的部分。
    int begin = -1;
    int end = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if (begin < 0) {
            if (normalizeMarkerLine(lines.at(i)) == QStringLiteral("改动历史 BEGIN")) begin = i;
        } else if (normalizeMarkerLine(lines.at(i)) == QStringLiteral("改动历史 END")) {
            end = i;
            break;
        }
    }
    if (begin >= 0 && end > begin) {
        content.html = renderVersionHistoryHtml(lines.mid(begin + 1, end - begin - 1));
    } else {
        content.html = renderVersionHistoryHtml(lines);
    }
    return content;
}
}  // namespace

EditorProtocolHost::EditorProtocolHost(const QString& launchMapDirectory, QWidget* parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("EditorProtocolHost"));
    setStyleSheet(QStringLiteral(
        "#EditorProtocolHost { background: #25282a; }"
        "#protocolHeader { background: #2e3235; border-bottom: 1px solid #4b5054; }"
        "#protocolSwitch { color: white; background: #486b7d; border: 1px solid #7193a5; "
        "border-radius: 3px; padding: 5px 12px; min-height: 26px; }"
        "#protocolSwitch:hover { background: #557d91; }"
        "#protocolSave { color: white; background: #4a7a4f; border: 1px solid #6e9c73; "
        "border-radius: 3px; padding: 5px 14px; min-height: 26px; font-weight: 600; }"
        "#protocolSave:hover { background: #578a5c; }"
        "#protocolSave:pressed { background: #3f6a44; }"
        "#protocolSave:disabled { color: #9a9a9a; background: #3b4a3d; border-color: #55655a; }"
        "#protocolVersionHelp { color: #d6e6ff; background: #3f5560; border: 1px solid #6f8a99; "
        "border-radius: 3px; padding: 5px 12px; min-height: 26px; font-weight: 600; }"
        "#protocolVersionHelp:hover { background: #4c6775; border-color: #8fb0c1; }"
        "#protocolVersionHelp:pressed { background: #33454e; }"
        "#pointCloudSource { color: #f5f5f5; background: #353a3d; border: 1px solid #666666; "
        "border-radius: 3px; padding: 4px 8px; min-height: 26px; min-width: 92px; }"
        "#pointCloudSource:hover { background: #40464a; border-color: #8a9ca5; }"
        "#pointCloudSource:focus { border-color: #7193a5; }"
        "#pointCloudSource::drop-down { border: 0; width: 20px; }"
        "#pointCloudSource QAbstractItemView { color: #f5f5f5; background: #2b2f32; "
        "border: 1px solid #7193a5; outline: 0; selection-color: #ffffff; "
        "selection-background-color: #486b7d; }"
        "#pointCloudSource QAbstractItemView::item { min-height: 26px; padding: 3px 8px; }"
        "#pointCloudSource QAbstractItemView::item:hover { background: #404f57; }"));

    QSettings settings;
    txtDirectory_ = settings.value(QStringLiteral("editor/txt/lastDirectory"), launchMapDirectory).toString();
    jsonDirectory_ = settings.value(QStringLiteral("editor/json/lastDirectory"), launchMapDirectory).toString();
    // 每次启动默认进入 JSON 页，不沿用上次停留的协议页。
    activeProtocol_ = Protocol::JsonV2;
    std::string configuredMode("auto");
    if (ros::isInitialized()) {
        ros::NodeHandle privateNh("~");
        privateNh.param("pointcloud_display_mode", configuredMode, configuredMode);
    }
    const QString initialMode = settings.contains(QStringLiteral("editor/pointCloudDisplayMode"))
        ? settings.value(QStringLiteral("editor/pointCloudDisplayMode")).toString()
        : QString::fromStdString(configuredMode);
    pointCloudDisplayMode_ = pointCloudDisplayModeFromKey(initialMode);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);
    auto* header = new QWidget(this);
    header->setObjectName(QStringLiteral("protocolHeader"));
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(10, 5, 10, 5);
    protocolLabel_ = new QLabel(header);
    protocolLabel_->setStyleSheet(QStringLiteral("color: #eeeeee; font-weight: 600;"));
    headerLayout->addWidget(protocolLabel_);
    // 顶部左上角的“保存”按钮：位于协议标题右侧、切换按钮左侧。
    saveButton_ = new QPushButton(QStringLiteral("保存"), header);
    saveButton_->setObjectName(QStringLiteral("protocolSave"));
    saveButton_->setToolTip(QStringLiteral("保存当前地图（快捷点 Ctrl+S）"));
    connect(saveButton_, &QPushButton::clicked, this, &EditorProtocolHost::onSaveClicked);
    headerLayout->addSpacing(12);
    headerLayout->addWidget(saveButton_);
    // “保存”按钮旁的版本帮助小按钮：点击读取 version.h 展示改动历史。
    versionHelpButton_ = new QPushButton(QStringLiteral("版本帮助"), header);
    versionHelpButton_->setObjectName(QStringLiteral("protocolVersionHelp"));
    versionHelpButton_->setToolTip(
        QStringLiteral("版本帮助：查看 version.h 中记录的改动历史"));
    versionHelpButton_->setCursor(Qt::PointingHandCursor);
    // 宽度随按钮文字自适应，不写死固定宽度。
    versionHelpButton_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    connect(versionHelpButton_, &QPushButton::clicked, this,
            &EditorProtocolHost::onVersionHelpClicked);
    headerLayout->addSpacing(6);
    headerLayout->addWidget(versionHelpButton_);
    headerLayout->addStretch();
    auto* pointCloudLabel = new QLabel(QStringLiteral("点云来源"), header);
    pointCloudLabel->setStyleSheet(QStringLiteral("color: #dddddd;"));
    quickAddStationCheck_ = new QCheckBox(QStringLiteral("快速添加站点"), header);
    quickAddStationCheck_->setObjectName(QStringLiteral("quickAddStationCheck"));
    quickAddStationCheck_->setStyleSheet(QStringLiteral(
        "#quickAddStationCheck { color: #dddddd; spacing: 6px; }"
        "#quickAddStationCheck:disabled { color: #808080; }"));
    quickAddStationEnabled_ = QSettings()
        .value(QStringLiteral("editor/json/quickAddStationEnabled"), false).toBool();
    quickAddStationCheck_->setChecked(quickAddStationEnabled_);
    connect(quickAddStationCheck_, &QCheckBox::toggled, this,
            &EditorProtocolHost::onQuickAddStationToggled);
    headerLayout->addWidget(quickAddStationCheck_);
    headerLayout->addSpacing(12);
    avoidancePreviewCheck_ = new QCheckBox(QStringLiteral("避障范围显示"), header);
    avoidancePreviewCheck_->setObjectName(QStringLiteral("avoidancePreviewCheck"));
    avoidancePreviewCheck_->setStyleSheet(QStringLiteral(
        "#avoidancePreviewCheck { color: #dddddd; spacing: 6px; }"
        "#avoidancePreviewCheck:disabled { color: #808080; }"));
    // 避障范围显示每次启动默认关闭。
    avoidancePreviewEnabled_ = false;
    avoidancePreviewCheck_->setChecked(avoidancePreviewEnabled_);
    connect(avoidancePreviewCheck_, &QCheckBox::toggled, this,
            &EditorProtocolHost::onAvoidancePreviewToggled);
    headerLayout->addWidget(avoidancePreviewCheck_);
    headerLayout->addSpacing(12);
    headerLayout->addWidget(pointCloudLabel);
    pointCloudSourceCombo_ = new QComboBox(header);
    pointCloudSourceCombo_->setObjectName(QStringLiteral("pointCloudSource"));
    pointCloudSourceCombo_->addItem(QStringLiteral("自动"), QStringLiteral("auto"));
    pointCloudSourceCombo_->addItem(QStringLiteral("外部"), QStringLiteral("external"));
    pointCloudSourceCombo_->addItem(QStringLiteral("导入"), QStringLiteral("imported"));
    pointCloudSourceCombo_->addItem(QStringLiteral("同时"), QStringLiteral("both"));
    pointCloudSourceCombo_->addItem(QStringLiteral("隐藏"), QStringLiteral("hidden"));
    const int modeIndex = pointCloudSourceCombo_->findData(
        pointCloudDisplayModeKey(pointCloudDisplayMode_));
    pointCloudSourceCombo_->setCurrentIndex(modeIndex >= 0 ? modeIndex : 0);
    connect(pointCloudSourceCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &EditorProtocolHost::onPointCloudDisplayModeChanged);
    headerLayout->addWidget(pointCloudSourceCombo_);
    switchButton_ = new QPushButton(header);
    switchButton_->setObjectName(QStringLiteral("protocolSwitch"));
    connect(switchButton_, &QPushButton::clicked, this, &EditorProtocolHost::switchProtocol);
    headerLayout->addWidget(switchButton_);
    root->addWidget(header);

    stack_ = new QStackedWidget(this);
    root->addWidget(stack_, 1);

    PointCloudManager& pointCloudManager = PointCloudManager::instance();
    connect(&pointCloudManager, &PointCloudManager::pointCloudLoaded, this,
            [this](const QString&, int) { refreshPointCloudDisplay(); });
    connect(&pointCloudManager, &PointCloudManager::pointCloudRemoved, this,
            [this](const QString&) { refreshPointCloudDisplay(); });
    connect(&pointCloudManager, &PointCloudManager::allPointCloudsCleared,
            this, &EditorProtocolHost::refreshPointCloudDisplay);

    activateProtocol(activeProtocol_);
}

bool EditorProtocolHost::pageDirty(Protocol protocol) const {
    if (protocol == Protocol::Txt) return txtPage_ && txtPage_->isDirty();
    return jsonPage_ && jsonPage_->isDirty();
}

bool EditorProtocolHost::savePage(Protocol protocol) {
    IEditorSessionPage* target = existingPage(protocol);
    if (!target) return true;  // 从未创建的页面没有可保存的内容
    const bool saved = target->save() == SaveResult::Success;
    if (saved && protocol == activeProtocol_) emitCurrentSnapshot();
    return saved;
}

void EditorProtocolHost::discardPage(Protocol protocol) {
    if (IEditorSessionPage* target = existingPage(protocol)) target->discardChanges();
}

IEditorSessionPage* EditorProtocolHost::existingPage(Protocol protocol) {
    if (protocol == Protocol::Txt) return txtPage_ ? static_cast<IEditorSessionPage*>(txtPage_) : nullptr;
    return jsonPage_ ? static_cast<IEditorSessionPage*>(jsonPage_) : nullptr;
}

bool EditorProtocolHost::confirmLeavePage(Protocol page) {
    if (!pageDirty(page)) return true;
    const QString protocol = page == Protocol::Txt ? QStringLiteral("TXT") : QStringLiteral("JSON V2");
    QMessageBox box(QMessageBox::Question, QStringLiteral("未保存的修改"),
                    QStringLiteral("%1 编辑器存在未保存修改。").arg(protocol),
                    QMessageBox::NoButton, this);
    QPushButton* save = box.addButton(QStringLiteral("保存"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(QStringLiteral("放弃"), QMessageBox::DestructiveRole);
    QPushButton* cancel = box.addButton(QStringLiteral("取消"), QMessageBox::RejectRole);
    box.setDefaultButton(save);
    // 保存动作由模态框的按钮统一处理：点“保存”后先关闭本框再执行保存，
    // 避免在模态事件循环里再叠一层保存提示/目录选择，出现多层嵌套模态。
    DialogPresenter::exec(&box, this);
    if (box.clickedButton() == save) return savePage(page);
    if (box.clickedButton() == discard) {
        discardPage(page);
        return true;
    }
    Q_UNUSED(cancel);
    return false;
}

void EditorProtocolHost::activateProtocol(Protocol protocol) {
    ensurePage(protocol);
    if (protocol == Protocol::Txt) {
        if (jsonPage_) {
            jsonPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
            jsonPage_->deactivate();
        }
        stack_->setCurrentWidget(txtPage_);
    } else {
        if (txtPage_) {
            txtPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
            txtPage_->deactivate();
        }
        stack_->setCurrentWidget(jsonPage_);
    }
    activeProtocol_ = protocol;
    pointCloudDisplayActive_ = true;
    refreshPointCloudDisplay();
    page(protocol)->activate();
    updateHeader();
    emitCurrentSnapshot();
}

void EditorProtocolHost::switchProtocol() {
    if (!confirmLeavePage(activeProtocol_)) return;
    activateProtocol(activeProtocol_ == Protocol::Txt ? Protocol::JsonV2 : Protocol::Txt);
}

bool EditorProtocolHost::requestExit() {
    if (!confirmLeavePage(activeProtocol_)) return false;
    const Protocol hiddenProtocol = activeProtocol_ == Protocol::Txt ? Protocol::JsonV2 : Protocol::Txt;
    return confirmLeavePage(hiddenProtocol);
}

void EditorProtocolHost::onChildExitRequested() {
    if (requestExit()) {
        emitCurrentSnapshot();
        emit exitEditRequested();
    }
}

void EditorProtocolHost::onPointCloudDisplayModeChanged(int index) {
    if (index < 0 || !pointCloudSourceCombo_) return;
    pointCloudDisplayMode_ = pointCloudDisplayModeFromKey(
        pointCloudSourceCombo_->itemData(index).toString());
    QSettings().setValue(QStringLiteral("editor/pointCloudDisplayMode"),
                         pointCloudDisplayModeKey(pointCloudDisplayMode_));
    refreshPointCloudDisplay();
}

void EditorProtocolHost::onAvoidancePreviewToggled(bool enabled) {
    avoidancePreviewEnabled_ = enabled;
    if (jsonPage_) jsonPage_->setAvoidancePreviewEnabled(enabled);
}

void EditorProtocolHost::onQuickAddStationToggled(bool enabled) {
    quickAddStationEnabled_ = enabled;
    QSettings().setValue(QStringLiteral("editor/json/quickAddStationEnabled"), enabled);
    if (!jsonPage_) return;
    jsonPage_->setQuickAddStationEnabled(enabled);
    if (enabled && activeProtocol_ == Protocol::JsonV2) jsonPage_->focusCanvas();
}

void EditorProtocolHost::onSaveClicked() {
    // 与 Ctrl+S 使用同一条保存流程：失败/取消时页面自己弹提示，
    // 保存成功时 savePage() 会刷新主界面用的快照。
    savePage(activeProtocol_);
}

void EditorProtocolHost::onVersionHelpClicked() {
    // 版本号与改动历史均来自头文件参数值，不在运行时读取文件。
    const VersionHelpContent content = buildVersionHelpContent(
        QStringLiteral(FORKLIFT_NAV_DEPLOY_VERSION),
        QString::fromUtf8(kForkliftNavDeployVersionHistory));
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("版本说明 V%1").arg(content.version));
    dialog.resize(620, 460);
    dialog.setStyleSheet(QStringLiteral(
        "QDialog { background: #2b2e30; }"
        "QLabel#versionHelpTitle { color: #ffffff; font-size: 15px; font-weight: 700; }"
        "QLabel#versionHelpSource { color: #9aa0a4; font-size: 11px; }"
        "QTextBrowser { background: #242628; color: #e8e8e8; "
        "border: 1px solid #4b5054; border-radius: 3px; }"
        "QPushButton { color: #eeeeee; background: #486b7d; border: 1px solid #7193a5; "
        "border-radius: 3px; padding: 5px 18px; min-height: 24px; }"
        "QPushButton:hover { background: #557d91; }"));

    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(14, 12, 14, 12);
    layout->setSpacing(8);
    auto* title = new QLabel(QStringLiteral("部署工具 V%1").arg(content.version), &dialog);
    title->setObjectName(QStringLiteral("versionHelpTitle"));
    layout->addWidget(title);
    auto* browser = new QTextBrowser(&dialog);
    browser->setOpenExternalLinks(false);
    browser->setHtml(content.html);
    layout->addWidget(browser, 1);
    auto* sourceLabel = new QLabel(
        QStringLiteral("版本信息与改动历史来自 version.h（编译期内置）"), &dialog);
    sourceLabel->setObjectName(QStringLiteral("versionHelpSource"));
    sourceLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(sourceLabel);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, &dialog);
    buttons->button(QDialogButtonBox::Close)->setText(QStringLiteral("关闭"));
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    DialogPresenter::exec(&dialog, this);
}

void EditorProtocolHost::updateHeader() {
    const bool jsonActive = activeProtocol_ != Protocol::Txt;
    if (quickAddStationCheck_) {
        // 快速添加站点依赖 JSON 页画布的鼠标坐标，TXT 页禁用以免误以为该开关无效。
        quickAddStationCheck_->setEnabled(jsonActive);
        quickAddStationCheck_->setToolTip(
            jsonActive ? QStringLiteral("开启后按 A 在车体当前位置添加站点（此时 A 不再旋转选中站点）")
                       : QStringLiteral("仅在 JSON schema_v2 编辑页生效"));
    }
    if (avoidancePreviewCheck_) {
        // 避障范围只存在于 JSON schema_v2 路径，TXT 页禁用以免误以为该开关无效。
        avoidancePreviewCheck_->setEnabled(jsonActive);
        avoidancePreviewCheck_->setToolTip(
            jsonActive ? QStringLiteral("在多选站点或修改路径避障参数时，以虚线显示避障范围")
                       : QStringLiteral("仅在 JSON schema_v2 编辑页生效"));
    }
    if (activeProtocol_ == Protocol::Txt) {
        protocolLabel_->setText(QStringLiteral("TXT 旧版地图编辑"));
        switchButton_->setText(QStringLiteral("切换到 JSON"));
    } else {
    protocolLabel_->setText(QStringLiteral("JSON schema_v2 地图编辑"));
        switchButton_->setText(QStringLiteral("切换到 TXT"));
    }
}

void EditorProtocolHost::emitCurrentSnapshot() {
    const std::optional<RenderSnapshot> snapshot = page(activeProtocol_)->savedSnapshot();
    if (snapshot.has_value()) emit renderSnapshotChanged(*snapshot);
}

void EditorProtocolHost::refreshPointCloudDisplay() {
    if (!pointCloudDisplayActive_) return;
    const bool importedDataAvailable = PointCloudManager::instance().hasData();
    page(activeProtocol_)->setPointCloudDisplayMode(pointCloudDisplayMode_,
                                                    importedDataAvailable);
    if (!pointCloudSourceCombo_) return;
    if (pointCloudDisplayMode_ == PointCloudDisplayMode::Auto) {
        pointCloudSourceCombo_->setToolTip(
            importedDataAvailable
                ? QStringLiteral("自动：当前显示编辑器导入点云")
                : QStringLiteral("自动：当前显示外部 /points_map"));
    } else {
        pointCloudSourceCombo_->setToolTip(QStringLiteral("选择点云显示来源"));
    }
}

void EditorProtocolHost::ensurePage(Protocol protocol) {
    if (protocol == Protocol::Txt && !txtPage_) {
        txtPage_ = new EditorModeWidget(txtDirectory_, stack_);
        txtPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
        stack_->addWidget(txtPage_);
        connect(txtPage_, &EditorModeWidget::exitEditRequested,
                this, &EditorProtocolHost::onChildExitRequested);
        connect(txtPage_, &EditorModeWidget::mapDirectoryChanged, this,
                [this](const QString& directory) {
                    txtDirectory_ = directory;
                    QSettings().setValue(QStringLiteral("editor/txt/lastDirectory"), directory);
                    emit mapDirectoryChanged(directory);
                    emitCurrentSnapshot();
                });
    } else if (protocol == Protocol::JsonV2 && !jsonPage_) {
        jsonPage_ = new JsonEditorWidget(jsonDirectory_, stack_);
        jsonPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
        jsonPage_->setAvoidancePreviewEnabled(avoidancePreviewEnabled_);
        jsonPage_->setQuickAddStationEnabled(quickAddStationEnabled_);
        stack_->addWidget(jsonPage_);
        connect(jsonPage_, &JsonEditorWidget::exitEditRequested,
                this, &EditorProtocolHost::onChildExitRequested);
        connect(jsonPage_, &JsonEditorWidget::switchProtocolRequested,
                this, &EditorProtocolHost::switchProtocol);
        connect(jsonPage_, &JsonEditorWidget::mapDirectoryChanged, this,
                [this](const QString& directory) {
                    jsonDirectory_ = directory;
                    QSettings().setValue(QStringLiteral("editor/json/lastDirectory"), directory);
                    emit mapDirectoryChanged(directory);
                    emitCurrentSnapshot();
                });
    }
}

IEditorSessionPage* EditorProtocolHost::page(Protocol protocol) {
    ensurePage(protocol);
    return protocol == Protocol::Txt
        ? static_cast<IEditorSessionPage*>(txtPage_)
        : static_cast<IEditorSessionPage*>(jsonPage_);
}

void EditorProtocolHost::forceRefreshEditorRviz() {
    ensurePage(activeProtocol_);
    pointCloudDisplayActive_ = true;
    refreshPointCloudDisplay();
    page(activeProtocol_)->activate();
}

void EditorProtocolHost::clearRvizMarkers() {
    pointCloudDisplayActive_ = false;
    if (txtPage_) {
        txtPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
        txtPage_->deactivateSession();
    }
    if (jsonPage_) {
        jsonPage_->setPointCloudDisplayMode(PointCloudDisplayMode::Hidden, false);
        jsonPage_->deactivateSession();
    }
}

}  // namespace forklift_nav
