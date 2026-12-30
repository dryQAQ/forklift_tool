/**
 * @file undo_redo_manager.cpp
 * @brief 撤销/恢复管理器实现
 *
 * 功能：
 * 1. 撤销：Ctrl+Z，恢复：Ctrl+Y
 * 2. 一次操作按照一次来记录，可能有多个属性改变，按照一次来撤销和恢复
 * 3. 通过 OperationManager 调用地图修改的模块
 * 4. 每一次撤销和恢复都需要日志记录
 * 5. 模块化添加撤销/恢复模块，不直接添加到 editor_mode_widget
 */
#include "forklift_nav_deploy/ui/undo_redo/undo_redo_manager.h"
#include "forklift_nav_deploy/ui/operation_command.h"
#include "forklift_nav_deploy/ui/editor_log_widget.h"
#include "forklift_nav_deploy/utils/logger.h"

#include <ros/ros.h>

namespace forklift_nav {

UndoRedoManager::UndoRedoManager(QObject* parent)
    : QObject(parent),
      operationManager_(nullptr),
      logWidget_(nullptr),
      parentWidget_(nullptr),
      undoCount_(0),
      redoCount_(0) {
}

UndoRedoManager::~UndoRedoManager() {
    // 快捷键由 EditorModeWidget 管理，无需在此清理
}

void UndoRedoManager::initialize(OperationManager* operationManager,
                                 EditorLogWidget* logWidget,
                                 QWidget* parentWidget) {
    Q_UNUSED(parentWidget);
    operationManager_ = operationManager;
    logWidget_ = logWidget;
    parentWidget_ = parentWidget;

    // 快捷键由页面各自的 EditorActionSet 注册，这里只管理命令状态。
    // 这样可以确保在事件过滤器层面正确处理快捷键

    // 监听 OperationManager 的栈变化信号
    if (operationManager_) {
        connect(operationManager_, &OperationManager::stackChanged,
                this, &UndoRedoManager::onStackChanged);
        // 监听操作执行信号以记录最近一次操作描述
        connect(operationManager_, &OperationManager::operationExecuted,
                this, [this](const QString& description, int, int) {
                    lastUndoDesc_ = description;
                });
        // 监听撤销/恢复信号
        connect(operationManager_, &OperationManager::operationUndone,
                this, [this](const QString& description) {
                    lastRedoDesc_ = description;
                });
        connect(operationManager_, &OperationManager::operationRedone,
                this, [this](const QString& description) {
                    lastUndoDesc_ = description;
                });
    }

    // 初始化状态
    updateState();
}

bool UndoRedoManager::canUndo() const {
    return operationManager_ && operationManager_->canUndo();
}

bool UndoRedoManager::canRedo() const {
    return operationManager_ && operationManager_->canRedo();
}

int UndoRedoManager::undoCount() const {
    return operationManager_ ? static_cast<int>(operationManager_->undoStackSize()) : 0;
}

int UndoRedoManager::redoCount() const {
    return operationManager_ ? static_cast<int>(operationManager_->redoStackSize()) : 0;
}

void UndoRedoManager::undo() {
    if (!operationManager_ || !operationManager_->canUndo()) {
        LOG_WARN("UndoRedoManager: Cannot undo - no operations to undo");
        return;
    }

    // 获取当前可撤销的操作描述（在撤销之前）
    QString descToUndo;
    if (operationManager_->undoStackSize() > 0) {
        // 从日志消息中提取描述
        descToUndo = QStringLiteral("操作");
    }

    // 执行撤销
    operationManager_->undo();

    LOG_INFO("UndoRedoManager: Undo executed");
}

void UndoRedoManager::redo() {
    if (!operationManager_ || !operationManager_->canRedo()) {
        LOG_WARN("UndoRedoManager: Cannot redo - no operations to redo");
        return;
    }

    // 执行恢复
    operationManager_->redo();

    LOG_INFO("UndoRedoManager: Redo executed");
}

QString UndoRedoManager::lastUndoDescription() const {
    return lastUndoDesc_;
}

QString UndoRedoManager::lastRedoDescription() const {
    return lastRedoDesc_;
}

void UndoRedoManager::onUndoTriggered() {
    // 获取即将撤销的操作的描述（直接从栈顶获取）
    QString descToUndo = operationManager_ ? operationManager_->topUndoDescription() : QString();

    // 执行撤销（OperationManager 会自动记录日志）
    undo();

    if (!descToUndo.isEmpty()) {
        LOG_INFO("UndoRedoManager: Undo executed for '%s'", descToUndo.toStdString().c_str());
    }
}

void UndoRedoManager::onRedoTriggered() {
    // 获取即将恢复的操作的描述（直接从栈顶获取）
    QString descToRedo = operationManager_ ? operationManager_->topRedoDescription() : QString();

    // 执行恢复（OperationManager 会自动记录日志）
    redo();

    if (!descToRedo.isEmpty()) {
        LOG_INFO("UndoRedoManager: Redo executed for '%s'", descToRedo.toStdString().c_str());
    }
}

void UndoRedoManager::onStackChanged(int undoSize, int redoSize) {
    undoCount_ = undoSize;
    redoCount_ = redoSize;

    // 更新撤销/恢复的描述
    if (operationManager_) {
        // 从 OperationManager 获取栈中的最后一个命令描述
        // 注意：这里只能获取到当前栈顶的描述，实际撤销时会撤销这个操作
        if (operationManager_->canUndo()) {
            // 可以通过监听 operationExecuted 信号来获取最近一次操作
        }
        if (operationManager_->canRedo()) {
            // 可以通过监听 operationRedone 信号来获取最近一次恢复
        }
    }

    updateState();
}

void UndoRedoManager::updateState() {
    bool canU = canUndo();
    bool canR = canRedo();
    int undoSz = undoCount();
    int redoSz = redoCount();

    emit stateChanged(canU, canR, undoSz, redoSz);

    LOG_DEBUG("UndoRedoManager: State updated - canUndo=%d, canRedo=%d, undoCount=%d, redoCount=%d",
              canU ? 1 : 0, canR ? 1 : 0, undoSz, redoSz);
}

} // namespace forklift_nav
