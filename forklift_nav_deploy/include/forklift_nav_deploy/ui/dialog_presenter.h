/**
 * @file dialog_presenter.h
 * @brief Consistent ownership and presentation for editor dialogs.
 */
#ifndef FORKLIFT_NAV_DEPLOY_DIALOG_PRESENTER_H
#define FORKLIFT_NAV_DEPLOY_DIALOG_PRESENTER_H

#include <algorithm>

#include <QApplication>
#include <QDialog>
#include <QFileDialog>
#include <QGuiApplication>
#include <QIcon>
#include <QPointer>
#include <QScreen>
#include <QTimer>
#include <QWidget>

namespace forklift_nav {

/** Keeps transient Qt dialogs above the window that initiated them on X11. */
class DialogPresenter {
public:
    static QWidget* ownerFor(QWidget* source) {
        if (source) return source->window();
        if (QWidget* modal = QApplication::activeModalWidget()) return modal->window();
        if (QWidget* active = QApplication::activeWindow()) return active->window();
        return nullptr;
    }

    static void configure(QDialog* dialog, QWidget* source) {
        if (!dialog) return;
        QWidget* const owner = ownerFor(source);
        Qt::WindowFlags flags = dialog->windowFlags();
        flags |= Qt::Dialog;
        flags &= ~Qt::WindowStaysOnTopHint;
        // 已经显示的窗口不再 reparent / 改 flags：重建原生窗口会丢失焦点，
        // 嵌套模态时容易留下“窗口存在但无法激活”的对话框（表现为界面卡死）。
        if (!dialog->isVisible()) {
            if (dialog->parentWidget() != owner) dialog->setParent(owner, flags);
            else if (dialog->windowFlags() != flags) dialog->setWindowFlags(flags);
        }
        dialog->setWindowModality(Qt::WindowModal);
    }

    static void present(QDialog* dialog, QWidget* source) {
        if (!dialog) return;
        configure(dialog, source);
        center(dialog, ownerFor(source));
        dialog->show();
        raiseAndActivate(dialog);
    }

    static int exec(QDialog* dialog, QWidget* source) {
        if (!dialog) return QDialog::Rejected;
        configure(dialog, source);
        center(dialog, ownerFor(source));
        raiseAndActivate(dialog);
        return dialog->exec();
    }

    /**
     * @brief 页面被禁用/隐藏前收起“以该页为父控件”的模态对话框。
     *
     * 禁用父控件会让正在 exec() 的模态框及其按钮整体失效、焦点变成 nullptr，
     * 但 exec() 不会返回，界面就此完全卡死（必须杀进程）。因此在 setEnabled(false)
     * 之前必须先 reject 掉这类对话框。
     *
     * 注意不能用 QWidget::isAncestorOf()：对“是窗口的子控件”（QDialog 带 parent）
     * 它返回 false（父链在窗口边界处中断），而这类对话框正是会被连带禁用的。
     *
     * @return 是否真的收起过对话框（供调用方记录日志）。
     */
    static bool dismissModalsOwnedBy(QWidget* page) {
        if (!page) return false;
        bool dismissed = false;
        for (int attempt = 0; attempt < 4; ++attempt) {
            QWidget* modal = QApplication::activeModalWidget();
            if (!modal || modal == page || !hasParent(page, modal)) return dismissed;
            dismissed = true;
            if (auto* dialog = qobject_cast<QDialog*>(modal)) dialog->reject();
            else modal->close();
        }
        return dismissed;
    }

    static int execAt(QDialog* dialog, QWidget* source, const QPoint& topLeft) {
        if (!dialog) return QDialog::Rejected;
        configure(dialog, source);
        moveToAvailableScreen(dialog, topLeft);
        raiseAndActivate(dialog);
        return dialog->exec();
    }

    // Mutter attaches window-modal transient dialogs to their owner, which
    // forces them to the center and prevents independent title-bar dragging.
    static int execDetachedAt(QDialog* dialog, QWidget* source,
                              const QPoint& topLeft) {
        if (!dialog) return QDialog::Rejected;
        QWidget* const owner = ownerFor(source);
        if (owner) dialog->setWindowIcon(owner->windowIcon());

        Qt::WindowFlags flags = dialog->windowFlags();
        flags |= Qt::Dialog | Qt::WindowTitleHint |
                 Qt::WindowSystemMenuHint | Qt::WindowCloseButtonHint;
        flags &= ~Qt::WindowStaysOnTopHint;
        dialog->setParent(nullptr, flags);
        dialog->setWindowModality(Qt::ApplicationModal);
        moveToAvailableScreen(dialog, topLeft);

        QPointer<QDialog> guarded(dialog);
        QTimer::singleShot(0, dialog, [guarded, topLeft]() {
            if (!guarded || !guarded->isVisible()) return;
            if (QWidget* modal = QApplication::activeModalWidget()) {
                if (modal != guarded.data()) return;
            }
            moveToAvailableScreen(guarded, topLeft);
            guarded->raise();
            guarded->activateWindow();
        });
        return dialog->exec();
    }

    static QString openFileName(QWidget* source, const QString& title,
                                const QString& directory, const QString& filter) {
        QFileDialog dialog(ownerFor(source), title, directory, filter);
        dialog.setFileMode(QFileDialog::ExistingFile);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        return exec(&dialog, source) == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
    }

    static QStringList openFileNames(QWidget* source, const QString& title,
                                     const QString& directory, const QString& filter) {
        QFileDialog dialog(ownerFor(source), title, directory, filter);
        dialog.setFileMode(QFileDialog::ExistingFiles);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        return exec(&dialog, source) == QDialog::Accepted ? dialog.selectedFiles() : QStringList();
    }

    static QString saveFileName(QWidget* source, const QString& title,
                                const QString& path, const QString& filter) {
        QFileDialog dialog(ownerFor(source), title, path, filter);
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        return exec(&dialog, source) == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
    }

    static QString existingDirectory(QWidget* source, const QString& title,
                                     const QString& directory,
                                     QFileDialog::Options options = QFileDialog::ShowDirsOnly) {
        QFileDialog dialog(ownerFor(source), title, directory);
        dialog.setFileMode(QFileDialog::Directory);
        dialog.setOption(QFileDialog::ShowDirsOnly, options.testFlag(QFileDialog::ShowDirsOnly));
        dialog.setOption(QFileDialog::DontResolveSymlinks,
                         options.testFlag(QFileDialog::DontResolveSymlinks));
        dialog.setOption(QFileDialog::DontUseNativeDialog, true);
        return exec(&dialog, source) == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
    }

private:
    /** parentWidget 链上是否包含 ancestor（忽略窗口边界，用于判断“对话框挂在该页上”）。 */
    static bool hasParent(const QWidget* ancestor, const QWidget* child) {
        for (const QWidget* w = child; w; w = w->parentWidget()) {
            if (w == ancestor) return true;
        }
        return false;
    }

    static void center(QDialog* dialog, QWidget* owner) {
        if (!dialog || !owner) return;
        const QSize size = dialog->sizeHint().expandedTo(dialog->minimumSize());
        const QRect frame = owner->frameGeometry();
        dialog->move(frame.center() - QPoint(size.width() / 2, size.height() / 2));
    }

    static void moveToAvailableScreen(QDialog* dialog, const QPoint& topLeft) {
        if (!dialog) return;
        const QSize size = dialog->size().expandedTo(
            dialog->sizeHint().expandedTo(dialog->minimumSize()));
        const QPoint center = topLeft + QPoint(size.width() / 2, size.height() / 2);
        QScreen* screen = nullptr;
        for (QScreen* candidate : QGuiApplication::screens()) {
            if (candidate && candidate->geometry().contains(center)) {
                screen = candidate;
                break;
            }
        }
        if (!screen) screen = QGuiApplication::primaryScreen();
        if (!screen) {
            dialog->move(topLeft);
            return;
        }
        const QRect available = screen->availableGeometry();
        const int maximumX = std::max(available.left(), available.right() - size.width() + 1);
        const int maximumY = std::max(available.top(), available.bottom() - size.height() + 1);
        dialog->move(qBound(available.left(), topLeft.x(), maximumX),
                     qBound(available.top(), topLeft.y(), maximumY));
    }

    static void raiseAndActivate(QDialog* dialog) {
        QPointer<QDialog> guarded(dialog);
        QTimer::singleShot(0, dialog, [guarded]() {
            if (!guarded || !guarded->isVisible()) return;
            // 已有别的模态窗口在跑时不要再抢焦点：多个 singleShot 互相抢焦点会把
            // 焦点丢到 nullptr，所有对话框都无法激活（表现为界面卡死）。
            if (QWidget* modal = QApplication::activeModalWidget()) {
                if (modal != guarded.data()) return;
            }
            guarded->raise();
            guarded->activateWindow();
        });
    }
};

}  // namespace forklift_nav

#endif
