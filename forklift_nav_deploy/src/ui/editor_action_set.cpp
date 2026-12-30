#include "forklift_nav_deploy/ui/editor_action_set.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QShortcut>
#include <QTextEdit>
#include <QWidget>

namespace forklift_nav {

namespace {

EditorActionDescriptor action(EditorActionId id, const QString& name,
                              std::initializer_list<QKeySequence> keys,
                              EditorActionScope scope = EditorActionScope::Page) {
    EditorActionDescriptor result;
    result.id = id;
    result.name = name;
    for (const QKeySequence& key : keys) result.shortcuts.push_back(key);
    result.scope = scope;
    return result;
}

bool isTextEditor(QWidget* widget) {
    return qobject_cast<QLineEdit*>(widget) || qobject_cast<QTextEdit*>(widget) ||
           qobject_cast<QPlainTextEdit*>(widget) || qobject_cast<QAbstractSpinBox*>(widget) ||
           qobject_cast<QComboBox*>(widget);
}

}  // namespace

QVector<EditorActionDescriptor> EditorActionSet::descriptors() {
    return {
        action(EditorActionId::NewDocument, QStringLiteral("新建"), {QKeySequence::New}),
        action(EditorActionId::OpenDocument, QStringLiteral("打开"), {QKeySequence::Open}),
        action(EditorActionId::Save, QStringLiteral("保存"), {QKeySequence::Save}),
        action(EditorActionId::SaveAs, QStringLiteral("另存为"), {QKeySequence::SaveAs}),
        action(EditorActionId::Search, QStringLiteral("搜索"), {QKeySequence::Find}),
        action(EditorActionId::Measure, QStringLiteral("测距"), {QKeySequence(Qt::CTRL | Qt::Key_Q)}),
        action(EditorActionId::Undo, QStringLiteral("撤销"), {QKeySequence::Undo}),
        action(EditorActionId::Redo, QStringLiteral("重做"),
               {QKeySequence(Qt::CTRL | Qt::Key_Y), QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_Z)}),
        action(EditorActionId::DeleteSelection, QStringLiteral("删除"), {QKeySequence::Delete},
               EditorActionScope::Canvas),
        action(EditorActionId::Cancel, QStringLiteral("取消"), {QKeySequence(Qt::Key_Escape)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveLeft, QStringLiteral("左移"), {QKeySequence(Qt::Key_Left)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveRight, QStringLiteral("右移"), {QKeySequence(Qt::Key_Right)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveUp, QStringLiteral("上移"), {QKeySequence(Qt::Key_Up)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveDown, QStringLiteral("下移"), {QKeySequence(Qt::Key_Down)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveForward, QStringLiteral("沿车头前移"),
               {QKeySequence(Qt::CTRL | Qt::Key_Up)}, EditorActionScope::Canvas),
        action(EditorActionId::MoveBackward, QStringLiteral("沿车头后移"),
               {QKeySequence(Qt::CTRL | Qt::Key_Down)}, EditorActionScope::Canvas),
        action(EditorActionId::MoveYawLeft, QStringLiteral("沿车头左移"),
               {QKeySequence(Qt::CTRL | Qt::Key_Left)}, EditorActionScope::Canvas),
        action(EditorActionId::MoveYawRight, QStringLiteral("沿车头右移"),
               {QKeySequence(Qt::CTRL | Qt::Key_Right)}, EditorActionScope::Canvas),
        action(EditorActionId::RotateLeft, QStringLiteral("逆时针旋转"), {QKeySequence(Qt::Key_A)},
               EditorActionScope::Canvas),
        action(EditorActionId::RotateRight, QStringLiteral("顺时针旋转"), {QKeySequence(Qt::Key_D)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveZUp, QStringLiteral("抬升"), {QKeySequence(Qt::Key_W)},
               EditorActionScope::Canvas),
        action(EditorActionId::MoveZDown, QStringLiteral("下降"), {QKeySequence(Qt::Key_S)},
               EditorActionScope::Canvas),
        action(EditorActionId::CyclePathDirection, QStringLiteral("切换路径方向"),
               {}, EditorActionScope::Canvas),
        action(EditorActionId::CommitVirtualPaths, QStringLiteral("提交虚拟路径"),
               {}, EditorActionScope::Canvas)};
}

EditorActionSet::EditorActionSet(QWidget* page, QWidget* canvas, QObject* parent)
    : QObject(parent), page_(page), canvas_(canvas) {
    for (const EditorActionDescriptor& descriptor : descriptors()) {
        Binding binding;
        binding.descriptor = descriptor;
        for (const QKeySequence& sequence : descriptor.shortcuts) {
            auto* shortcut = new QShortcut(sequence, page_);
            shortcut->setContext(Qt::WidgetWithChildrenShortcut);
            connect(shortcut, &QShortcut::activated, this, [this, id = descriptor.id]() {
                for (const Binding& candidate : bindings_) {
                    if (candidate.descriptor.id != id || !candidate.handler ||
                        !scopeAllows(candidate.descriptor)) continue;
                    candidate.handler();
                    return;
                }
            });
            binding.shortcuts.push_back(shortcut);
        }
        bindings_.push_back(binding);
    }
}

void EditorActionSet::bind(EditorActionId id, const std::function<void()>& handler) {
    for (Binding& binding : bindings_) {
        if (binding.descriptor.id == id) {
            binding.handler = handler;
            return;
        }
    }
}

void EditorActionSet::setActive(bool active) {
    active_ = active;
    for (Binding& binding : bindings_) {
        for (QShortcut* shortcut : binding.shortcuts) shortcut->setEnabled(active);
    }
}

bool EditorActionSet::scopeAllows(const EditorActionDescriptor& descriptor) const {
    if (!active_ || !page_ || !page_->isEnabled()) return false;
    // 快捷键以 WidgetWithChildrenShortcut 挂在 page_ 上，页面自己弹出的模态框
    // （保存提示、「未保存的修改」等）就是 page_ 的子控件，焦点落在其按钮上时
    // “焦点在 page_ 子树内”依然成立；再加上按键可能先于模态生效/焦点转移被派发，
    // Ctrl+S 有机会在模态事件循环里重入 saveSession()，叠加多层提示框并把界面锁死。
    // 因此只要有模态窗口就拒绝触发编辑器动作；模态框内的按钮是直接调用，不依赖快捷键。
    if (QApplication::activeModalWidget()) return false;
    QWidget* focus = QApplication::focusWidget();
    if (descriptor.scope == EditorActionScope::Canvas) {
        return canvas_ && focus && (focus == canvas_ || canvas_->isAncestorOf(focus));
    }
    if (focus && isTextEditor(focus) &&
        (descriptor.id == EditorActionId::Undo || descriptor.id == EditorActionId::Redo ||
         descriptor.id == EditorActionId::DeleteSelection)) {
        return false;
    }
    return !focus || focus == page_ || page_->isAncestorOf(focus);
}

}  // namespace forklift_nav
