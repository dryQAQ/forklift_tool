#include "forklift_nav_deploy/ui/editor_protocol_host.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <string>

#include <ros/ros.h>

#include "forklift_nav_deploy/point_cloud/point_cloud_manager.h"
#include "forklift_nav_deploy/ui/dialog_presenter.h"
#include "forklift_nav_deploy/ui/editor_mode_widget.h"
#include "forklift_nav_deploy/ui/json_editor_widget.h"

namespace forklift_nav {

EditorProtocolHost::EditorProtocolHost(const QString& launchMapDirectory, QWidget* parent)
    : QWidget(parent) {
    setObjectName(QStringLiteral("EditorProtocolHost"));
    setStyleSheet(QStringLiteral(
        "#EditorProtocolHost { background: #25282a; }"
        "#protocolHeader { background: #2e3235; border-bottom: 1px solid #4b5054; }"
        "#protocolHeader QPushButton { color: white; background: #486b7d; border: 1px solid #7193a5; "
        "border-radius: 3px; padding: 5px 12px; min-height: 26px; }"
        "#protocolHeader QPushButton:hover { background: #557d91; }"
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
    const QString storedProtocol = settings.value(QStringLiteral("editor/activeProtocol"), QStringLiteral("txt")).toString();
    activeProtocol_ = storedProtocol == QStringLiteral("json") ? Protocol::JsonV2 : Protocol::Txt;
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
    headerLayout->addStretch();
    auto* pointCloudLabel = new QLabel(QStringLiteral("点云来源"), header);
    pointCloudLabel->setStyleSheet(QStringLiteral("color: #dddddd;"));
    avoidancePreviewCheck_ = new QCheckBox(QStringLiteral("避障范围显示"), header);
    avoidancePreviewCheck_->setObjectName(QStringLiteral("avoidancePreviewCheck"));
    avoidancePreviewCheck_->setStyleSheet(QStringLiteral(
        "#avoidancePreviewCheck { color: #dddddd; spacing: 6px; }"
        "#avoidancePreviewCheck:disabled { color: #808080; }"));
    avoidancePreviewEnabled_ = QSettings()
        .value(QStringLiteral("editor/json/avoidancePreviewEnabled"), false).toBool();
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
    auto* save = new QPushButton(QStringLiteral("保存"), header);
    save->setObjectName(QStringLiteral("protocolSave"));
    connect(save, &QPushButton::clicked, this, [this]() { savePage(activeProtocol_); });
    headerLayout->addWidget(save);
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
    const bool saved = page(protocol)->save() == SaveResult::Success;
    if (saved && protocol == activeProtocol_) emitCurrentSnapshot();
    return saved;
}

void EditorProtocolHost::discardPage(Protocol protocol) {
    page(protocol)->discardChanges();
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
    QSettings().setValue(QStringLiteral("editor/activeProtocol"),
                         protocol == Protocol::Txt ? QStringLiteral("txt") : QStringLiteral("json"));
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
    QSettings().setValue(QStringLiteral("editor/json/avoidancePreviewEnabled"), enabled);
    if (jsonPage_) jsonPage_->setAvoidancePreviewEnabled(enabled);
}

void EditorProtocolHost::updateHeader() {
    const bool jsonActive = activeProtocol_ != Protocol::Txt;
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
