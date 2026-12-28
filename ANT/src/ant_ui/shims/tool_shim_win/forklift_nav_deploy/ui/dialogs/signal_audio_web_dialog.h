/**
 * @file signal_audio_web_dialog.h
 * @brief Windows 下的音频试听对话框替身（POSIX 版依赖 pipe + 外部浏览器）
 *
 * 工具原版在头文件里嵌入了 `SignalAudioWebSession`（用 POSIX 管道控制浏览器），
 * Windows 无等价机制。这里提供同名同签名的薄撑类：界面仍可打开、
 * 明确提示"仅 Linux 版提供"，避免按钮静默失效。
 *
 * 该文件仅在 tool_shim 的 include 路径中生效（先于工具源码目录），
 * 因此只在「音频预览不可用」的配置里被选中。
 */
#ifndef FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_DIALOG_H
#define FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_DIALOG_H

#include <QDialog>
#include <QString>

namespace forklift_nav
{

class SignalAudioWebDialog : public QDialog
{
public:
  SignalAudioWebDialog(int soundId, const QString& description,
                       const QString& defaultDirectory, QWidget* parent = nullptr);

private:
  int soundId_;
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_SIGNAL_AUDIO_WEB_DIALOG_H
