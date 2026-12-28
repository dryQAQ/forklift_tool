/**
 * @file signal_audio_web_dialog_stub.cpp
 * @brief Windows 下的音频试听对话框桩（POSIX 版用 pipe + QSocketNotifier）
 *
 * 工具的 `signal_audio_web_session` 通过管道控制外部浏览器进程做音频试听，
 * Windows 没有等价机制。这里提供同名同签名的桩：界面仍可点开、
 * 明确告知"此功能仅 Linux 版提供"，而不是让按钮静默失效或链接失败。
 *
 * 仅在 ANT_UI_AUDIO_PREVIEW_UNAVAILABLE 定义时编译（交叉编译到 Windows）。
 */
#ifdef ANT_UI_AUDIO_PREVIEW_UNAVAILABLE

#include "forklift_nav_deploy/ui/dialogs/signal_audio_web_dialog.h"

#include <QDialogButtonBox>
#include <QLabel>
#include <QVBoxLayout>

namespace forklift_nav
{

SignalAudioWebDialog::SignalAudioWebDialog(int soundId, const QString& description,
                                           const QString& defaultDirectory, QWidget* parent)
  : QDialog(parent), soundId_(soundId)
{
  Q_UNUSED(description);
  Q_UNUSED(defaultDirectory);

  setWindowTitle(QStringLiteral("音频试听 #%1").arg(soundId));
  auto* layout = new QVBoxLayout(this);

  auto* hint = new QLabel(
      QStringLiteral("音频试听需要连接外部浏览器进程（POSIX 管道），\n"
                     "Windows 版暂不提供。请在 Linux 车体侧完成音频配置。"),
      this);
  hint->setWordWrap(true);
  layout->addWidget(hint);

  auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  layout->addWidget(buttons);
}

}  // namespace forklift_nav

#endif  // ANT_UI_AUDIO_PREVIEW_UNAVAILABLE
