/**
 * @file undo_redo_manager.h
 * @brief 撤销/恢复管理器模块
 *
 * 功能：
 * 1. 撤销：Ctrl+Z，恢复：Ctrl+Y
 * 2. 一次操作按照一次来记录，可能有多个属性改变，按照一次来撤销和恢复
 * 3. 通过 OperationManager 调用地图修改的模块
 * 4. 每一次撤销和恢复都需要日志记录
 * 5. 模块化添加撤销/恢复模块，不直接添加到 editor_mode_widget
 *
 * 设计原则：
 * - 独立模块，可复用
 * - 通过 OperationManager 执行操作
 * - 自动记录撤销/恢复日志
 * - 快捷键由 EditorModeWidget 事件过滤器统一处理
 */
#ifndef UNDO_REDO_MANAGER_H
#define UNDO_REDO_MANAGER_H

#include <QObject>
#include <QString>
#include <memory>
#include <vector>

namespace forklift_nav {

// Forward declaration
class OperationManager;
class EditorLogWidget;

/**
 * @brief 撤销/恢复管理器
 *
 * 独立模块，管理撤销/恢复操作：
 * - 监听 OperationManager 的操作执行
 * - 提供撤销/恢复接口供外部调用
 * - 自动记录撤销/恢复日志
 * - 提供状态信号用于 UI 更新
 *
 * 注意：快捷键（Ctrl+Z/Ctrl+Y）由 EditorActionSet 统一路由
 */
class UndoRedoManager : public QObject {
    Q_OBJECT

public:
    /**
     * @brief 构造函数
     * @param parent 父对象
     */
    explicit UndoRedoManager(QObject* parent = nullptr);

    /**
     * @brief 析构函数
     */
    ~UndoRedoManager() override;

    /**
     * @brief 初始化管理器
     * @param operationManager 操作管理器指针
     * @param logWidget 日志记录控件指针
     * @param parentWidget 父窗口指针（预留）
     */
    void initialize(OperationManager* operationManager,
                    EditorLogWidget* logWidget,
                    QWidget* parentWidget);

    /**
     * @brief 检查是否可以撤销
     * @return true 如果可以撤销
     */
    bool canUndo() const;

    /**
     * @brief 检查是否可以恢复
     * @return true 如果可以恢复
     */
    bool canRedo() const;

    /**
     * @brief 获取撤销栈大小
     * @return 撤销栈中的操作数量
     */
    int undoCount() const;

    /**
     * @brief 获取恢复栈大小
     * @return 恢复栈中的操作数量
     */
    int redoCount() const;

    /**
     * @brief 执行撤销
     */
    void undo();

    /**
     * @brief 执行恢复
     */
    void redo();

    /**
     * @brief 撤销触发（供 EditorActionSet 回调调用）
     */
    void onUndoTriggered();

    /**
     * @brief 恢复触发（供 EditorActionSet 回调调用）
     */
    void onRedoTriggered();

    /**
     * @brief 获取撤销栈中最近一次操作的描述
     * @return 操作描述
     */
    QString lastUndoDescription() const;

    /**
     * @brief 获取恢复栈中最近一次操作的描述
     * @return 操作描述
     */
    QString lastRedoDescription() const;

signals:
    /**
     * @brief 撤销/恢复状态改变信号
     * @param canUndo 是否可以撤销
     * @param canRedo 是否可以恢复
     * @param undoCount 撤销栈大小
     * @param redoCount 恢复栈大小
     */
    void stateChanged(bool canUndo, bool canRedo, int undoCount, int redoCount);

    /**
     * @brief 撤销操作完成信号
     * @param description 撤销的操作描述
     */
    void undone(const QString& description);

    /**
     * @brief 恢复操作完成信号
     * @param description 恢复的操作描述
     */
    void redone(const QString& description);

private slots:
    /**
     * @brief 内部状态改变槽函数
     */
    void onStackChanged(int undoSize, int redoSize);

private:
    /**
     * @brief 更新状态并发送信号
     */
    void updateState();

    OperationManager* operationManager_;
    EditorLogWidget* logWidget_;
    QWidget* parentWidget_;

    int undoCount_;
    int redoCount_;
    QString lastUndoDesc_;
    QString lastRedoDesc_;
};

} // namespace forklift_nav

#endif // UNDO_REDO_MANAGER_H
