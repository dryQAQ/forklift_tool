#ifndef ANT_UI_PROTOCOL_VEHICLE_LOG_RECEIVER_H
#define ANT_UI_PROTOCOL_VEHICLE_LOG_RECEIVER_H

#include <QObject>
#include <QThread>

#include "ant_ui/storage/remote_fs.h"

namespace ant_ui {
namespace protocol {

class VehicleClient;

class VehicleLogReceiver final : public QObject {
  Q_OBJECT

 public:
  explicit VehicleLogReceiver(VehicleClient* client, QObject* parent = nullptr);
  ~VehicleLogReceiver() override;
  void list(quint64 connection, const QString& path, view::IRemoteFs::ListCallback callback);
  void start(quint64 connection, const QString& source, const QString& destination);
  void cancel();
  void abandonList();

 signals:
  void progress(qint64 saved, qint64 total, double bytesPerSecond);
  void finished(const QString& path, const QString& error);

 private:
  class Worker;
  QThread thread_;
  Worker* worker_;
  view::IRemoteFs::ListCallback listCallback_;
  quint64 listGeneration_ = 0;
};

}  // namespace protocol
}  // namespace ant_ui

#endif
