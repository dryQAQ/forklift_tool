#ifndef ANT_VEHICLE_LOG_SERVICE_H
#define ANT_VEHICLE_LOG_SERVICE_H

#include <QByteArray>
#include <QString>

#include <functional>
#include <memory>

namespace ant_vehicle_logs {

// Kept identical in both independently deployed gateway packages.
class Service {
 public:
  using Send = std::function<bool(const QByteArray&)>;

  Service();
  ~Service();
  void setRoot(const QString& path);
  bool ready() const;
  void request(quint64 connection, const QByteArray& frame, int frameLimit, Send send);
  void disconnected(quint64 connection);
  void stop();

 private:
  class Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace ant_vehicle_logs

#endif
