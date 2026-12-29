#ifndef ANT_UI_PERCEPTION_PERCEPTION_CLOUD_STREAM_H
#define ANT_UI_PERCEPTION_PERCEPTION_CLOUD_STREAM_H

#include "ant_ui/perception/perception_types.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QMutex>
#include <QQueue>
#include <QWaitCondition>

#include <array>
#include <thread>

namespace ant_ui
{
namespace perception
{

// IO 线程只替换每个话题的最新消息。界面按绘制节奏取结果，最多一个后台解码任务。
class PerceptionCloudStream
{
public:
  enum class Mode { Off, Calibration, Intrusion };

  PerceptionCloudStream();
  ~PerceptionCloudStream();
  static bool accepts(const QString& topic);
  void receive(const QString& topic, const QByteArray& message);
  void clear();
  void setMode(Mode mode);
  bool poll(const PerceptionConfig& config, QHash<QString, QVector<Point3f>>* clouds);

private:
  struct Frame
  {
    QByteArray message;
    qint64 receivedAtMs;
  };

  using Bounds = std::array<float, 6>;
  static QVector<Bounds> enabledBoxes(const PerceptionConfig& config);
  void decodeLoop();
  void invalidate();

  QElapsedTimer clock_;
  QMutex mutex_;
  QWaitCondition wake_;
  QQueue<QString> order_;
  QHash<QString, Frame> pending_;
  QHash<QString, QVector<Point3f>> visible_;
  QHash<QString, qint64> displayExpiresAt_;
  Mode mode_{Mode::Off};
  QVector<Bounds> boxes_;
  quint64 generation_{0};
  bool dirty_{false};
  bool stopping_{false};
  std::thread worker_;
};

}  // namespace perception
}  // namespace ant_ui

#endif
