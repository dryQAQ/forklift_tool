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
        dialog->setParent(owner, flags);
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
            guarded->raise();
            guarded->activateWindow();
        });
    }
};

}  // namespace forklift_nav

#endif
