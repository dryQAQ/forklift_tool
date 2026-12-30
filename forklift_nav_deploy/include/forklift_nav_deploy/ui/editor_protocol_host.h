#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_PROTOCOL_HOST_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_PROTOCOL_HOST_H

#include <QWidget>
#include "forklift_nav_deploy/ui/editor_session_page.h"

class QLabel;
class QCheckBox;
class QComboBox;
class QPushButton;
class QStackedWidget;

namespace forklift_nav {

class EditorModeWidget;
class JsonEditorWidget;

class EditorProtocolHost : public QWidget {
    Q_OBJECT

public:
    enum class Protocol { Txt, JsonV2 };

    explicit EditorProtocolHost(const QString& launchMapDirectory = QString(), QWidget* parent = nullptr);

    void forceRefreshEditorRviz();
    void clearRvizMarkers();
    bool requestExit();
    Protocol activeProtocol() const { return activeProtocol_; }
    PointCloudDisplayMode pointCloudDisplayMode() const { return pointCloudDisplayMode_; }

signals:
    void exitEditRequested();
    void mapDirectoryChanged(const QString& directory);
    void renderSnapshotChanged(const RenderSnapshot& snapshot);

private slots:
    void switchProtocol();
    void onChildExitRequested();
    void onPointCloudDisplayModeChanged(int index);
    void onAvoidancePreviewToggled(bool enabled);
    void onQuickAddStationToggled(bool enabled);
    /** 顶部“保存”按钮：保存当前活动页（与 Ctrl+S 走同一保存流程）。 */
    void onSaveClicked();
    /** 顶部“?”按钮：读取 version.h 并展示版本改动历史。 */
    void onVersionHelpClicked();

private:
    bool confirmLeavePage(Protocol protocol);
    bool pageDirty(Protocol protocol) const;
    bool savePage(Protocol protocol);
    void discardPage(Protocol protocol);
    void activateProtocol(Protocol protocol);
    void ensurePage(Protocol protocol);
    IEditorSessionPage* page(Protocol protocol);
    /** 只返回已经创建过的页面；确认离开时不能用 page() 隐式创建另一个协议页。 */
    IEditorSessionPage* existingPage(Protocol protocol);
    void updateHeader();
    void emitCurrentSnapshot();
    void refreshPointCloudDisplay();

    QStackedWidget* stack_ = nullptr;
    EditorModeWidget* txtPage_ = nullptr;
    JsonEditorWidget* jsonPage_ = nullptr;
    QLabel* protocolLabel_ = nullptr;
    QCheckBox* quickAddStationCheck_ = nullptr;
    QCheckBox* avoidancePreviewCheck_ = nullptr;
    QComboBox* pointCloudSourceCombo_ = nullptr;
    /** 顶部左侧的“保存”按钮：保存当前活动的编辑器页面。 */
    QPushButton* saveButton_ = nullptr;
    /** “保存”按钮旁的版本帮助小按钮：弹窗显示 version.h 中的改动历史。 */
    QPushButton* versionHelpButton_ = nullptr;
    QPushButton* switchButton_ = nullptr;
    Protocol activeProtocol_ = Protocol::JsonV2;
    PointCloudDisplayMode pointCloudDisplayMode_ = PointCloudDisplayMode::Auto;
    bool avoidancePreviewEnabled_ = false;
    bool quickAddStationEnabled_ = false;
    bool pointCloudDisplayActive_ = true;
    QString txtDirectory_;
    QString jsonDirectory_;
};

}  // namespace forklift_nav

#endif
