#ifndef FORKLIFT_NAV_DEPLOY_EDITOR_ACTION_SET_H
#define FORKLIFT_NAV_DEPLOY_EDITOR_ACTION_SET_H

#include <functional>

#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QVector>

class QShortcut;
class QWidget;

namespace forklift_nav {

enum class EditorActionId {
    NewDocument,
    OpenDocument,
    Save,
    SaveAs,
    Search,
    Measure,
    Undo,
    Redo,
    DeleteSelection,
    Cancel,
    MoveLeft,
    MoveRight,
    MoveUp,
    MoveDown,
    MoveForward,
    MoveBackward,
    MoveYawLeft,
    MoveYawRight,
    RotateLeft,
    RotateRight,
    MoveZUp,
    MoveZDown,
    CyclePathDirection,
    CommitVirtualPaths
};

enum class EditorActionScope {
    Page,
    Canvas
};

struct EditorActionDescriptor {
    EditorActionId id;
    QString name;
    QList<QKeySequence> shortcuts;
    EditorActionScope scope = EditorActionScope::Page;
};

class EditorActionSet : public QObject {
    Q_OBJECT

public:
    explicit EditorActionSet(QWidget* page, QWidget* canvas, QObject* parent = nullptr);

    static QVector<EditorActionDescriptor> descriptors();
    void bind(EditorActionId id, const std::function<void()>& handler);
    void setActive(bool active);
    bool isActive() const { return active_; }

private:
    struct Binding {
        EditorActionDescriptor descriptor;
        QVector<QShortcut*> shortcuts;
        std::function<void()> handler;
    };

    bool scopeAllows(const EditorActionDescriptor& descriptor) const;

    QWidget* page_ = nullptr;
    QWidget* canvas_ = nullptr;
    bool active_ = true;
    // 单个 handler 执行期间屏蔽同组快捷键的再次触发：handler 可能打开模态
    // 对话框（如 Save 的目录选择），嵌套事件循环里连按快捷键不得再叠一层窗口。
    bool dispatching_ = false;
    QVector<Binding> bindings_;
};

}  // namespace forklift_nav

#endif
