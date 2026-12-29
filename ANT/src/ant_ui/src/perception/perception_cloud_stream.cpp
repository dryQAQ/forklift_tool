#include "ant_ui/perception/perception_cloud_stream.h"
#include "ant_ui/protocol/perception_cloud_topics.h"

#include <QDataStream>
#include <QIODevice>
#include <QMutexLocker>
#include <QtEndian>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ant_ui
{
namespace perception
{
namespace
{

// 待解码帧仍按 500 ms 淘汰。显示中的最近一帧可跨过约 1 s 的到帧间隔。
constexpr qint64 kMaxDecodeAgeMs = 500;
constexpr qint64 kDisplayTimeoutMs = 1500;

struct Coordinate
{
  quint32 offset{0};
  quint8 type{0};

  float read(const char* point, bool bigEndian) const
  {
    const char* data = point + offset;
    if (type == 7)  // sensor_msgs/PointField::FLOAT32
    {
      const quint32 bits = bigEndian ? qFromBigEndian<quint32>(data) : qFromLittleEndian<quint32>(data);
      float value;
      std::memcpy(&value, &bits, sizeof(value));
      return value;
    }
    const quint64 bits = bigEndian ? qFromBigEndian<quint64>(data) : qFromLittleEndian<quint64>(data);
    double value;
    std::memcpy(&value, &bits, sizeof(value));
    return static_cast<float>(value);
  }
};

// ROS1 的字符串长度和消息头使用小端，点数据单独由 is_bigendian 指定。
bool readName(QDataStream& stream, QByteArray* name)
{
  quint32 size = 0;
  stream >> size;
  if (stream.status() != QDataStream::Ok || size > 255 || size > stream.device()->bytesAvailable())
    return false;
  name->resize(static_cast<int>(size));
  return stream.readRawData(name->data(), name->size()) == name->size();
}

template<typename Keep>
void appendPoints(const QByteArray& message, Keep keep, QVector<Point3f>* points)
{
  QDataStream stream(message);
  stream.setByteOrder(QDataStream::LittleEndian);
  // Header.seq 和 Header.stamp，随后为已标定点的车体坐标系。
  QByteArray name;
  if (stream.skipRawData(12) != 12 || !readName(stream, &name) ||
      (name != "base_link" && name != "/base_link"))
    return;

  quint32 height = 0, width = 0, fieldCount = 0;
  stream >> height >> width >> fieldCount;
  if (width == 0 || height == 0 || fieldCount > quint64(stream.device()->bytesAvailable()) / 13)
    return;

  Coordinate axes[3];
  for (quint32 i = 0; i < fieldCount; ++i)
  {
    if (!readName(stream, &name)) return;
    quint32 offset = 0, count = 0;
    quint8 type = 0;
    stream >> offset >> type >> count;
    if (name != "x" && name != "y" && name != "z") continue;
    if ((type != 7 && type != 8) || count != 1) return;
    axes[name.at(0) - 'x'] = {offset, type};
  }

  quint8 bigEndian = 0;
  quint32 pointStep = 0, rowStep = 0, dataSize = 0;
  stream >> bigEndian >> pointStep >> rowStep >> dataSize;
  if (stream.status() != QDataStream::Ok || bigEndian > 1 ||
      quint64(pointStep) * width > rowStep || quint64(rowStep) * height != dataSize ||
      stream.device()->bytesAvailable() != qint64(dataSize) + 1)  // 尾字节 is_dense
    return;
  for (const Coordinate& axis : axes)
  {
    const int bytes = axis.type == 7 ? 4 : 8;
    if (axis.type == 0 || quint64(axis.offset) + bytes > pointStep) return;
  }

  const char* data = message.constData() + stream.device()->pos();
  for (quint32 row = 0; row < height; ++row)
  {
    const char* point = data + row * rowStep;
    for (quint32 col = 0; col < width; ++col, point += pointStep)
    {
      const Point3f xyz{axes[0].read(point, bigEndian), axes[1].read(point, bigEndian),
                        axes[2].read(point, bigEndian)};
      if (std::isfinite(xyz.x) && std::isfinite(xyz.y) && std::isfinite(xyz.z) && keep(xyz))
        points->append(xyz);
    }
  }
}

}  // namespace

PerceptionCloudStream::PerceptionCloudStream()
{
  clock_.start();
}

PerceptionCloudStream::~PerceptionCloudStream()
{
  {
    QMutexLocker lock(&mutex_);
    stopping_ = true;
    wake_.wakeOne();
  }
  if (worker_.joinable()) worker_.join();
}

bool PerceptionCloudStream::accepts(const QString& topic)
{
  return protocol::isPerceptionCloudTopic(topic);
}

void PerceptionCloudStream::receive(const QString& topic, const QByteArray& message)
{
  if (!accepts(topic)) return;
  QMutexLocker lock(&mutex_);
  if (mode_ == Mode::Off) return;
  if (!pending_.contains(topic)) order_.enqueue(topic);
  pending_.insert(topic, {message, clock_.elapsed()});
  wake_.wakeOne();
}

void PerceptionCloudStream::invalidate()
{
  ++generation_;
  pending_.clear();
  order_.clear();
  visible_.clear();
  displayExpiresAt_.clear();
  dirty_ = true;
}

void PerceptionCloudStream::clear()
{
  QMutexLocker lock(&mutex_);
  invalidate();
}

void PerceptionCloudStream::setMode(Mode mode)
{
  QMutexLocker lock(&mutex_);
  if (mode_ == mode) return;
  mode_ = mode;
  invalidate();
  if (mode != Mode::Off && !worker_.joinable())
    worker_ = std::thread(&PerceptionCloudStream::decodeLoop, this);
}

QVector<PerceptionCloudStream::Bounds> PerceptionCloudStream::enabledBoxes(
    const PerceptionConfig& config)
{
  QVector<Bounds> result;
  const auto addBoxes = [&result](const QVector<BoxSpec>& boxes) {
    for (const BoxSpec& box : boxes)
    {
      if (!box.enabled || box.length <= 0 || box.width <= 0 || box.height <= 0) continue;
      result.append(Bounds{float(box.centerX - box.length / 2), float(box.centerX + box.length / 2),
                           float(box.centerY - box.width / 2), float(box.centerY + box.width / 2),
                           float(box.centerZ - box.height / 2), float(box.centerZ + box.height / 2)});
    }
  };
  for (const auto& direction : config.directions)
  {
    if (!direction.enabled) continue;
    for (const auto& group : direction.groups)
    {
      if (!group.enabled) continue;
      addBoxes(group.decelBoxes);
      addBoxes(group.stopBoxes);
    }
  }
  if (config.route.enabled)
  {
    if (config.route.stopZone.enabled) addBoxes(config.route.stopZone.boxes);
    if (config.route.decelZone.enabled) addBoxes(config.route.decelZone.boxes);
  }
  return result;
}

void PerceptionCloudStream::decodeLoop()
{
  QMutexLocker lock(&mutex_);
  for (;;)
  {
    while (!stopping_ && pending_.isEmpty()) wake_.wait(&mutex_);
    if (stopping_) return;
    // 只取一个话题。等待期间新数据原位覆盖同一路消息，各路按到达顺序轮流解码。
    const quint64 generation = generation_;
    const auto boxes = boxes_;
    const bool full = mode_ == Mode::Calibration;
    const QString topic = order_.dequeue();
    const Frame frame = pending_.take(topic);
    if (clock_.elapsed() - frame.receivedAtMs >= kMaxDecodeAgeMs) continue;
    lock.unlock();
    QVector<Point3f> points;
    if (full || !boxes.isEmpty())
    {
      appendPoints(frame.message, [full, &boxes](const Point3f& p) {
        if (full) return true;
        return std::any_of(boxes.cbegin(), boxes.cend(), [&p](const Bounds& b) {
          return p.x >= b[0] && p.x <= b[1] && p.y >= b[2] && p.y <= b[3] &&
                 p.z >= b[4] && p.z <= b[5];
        });
      }, &points);
    }
    lock.relock();
    if (generation != generation_ || clock_.elapsed() - frame.receivedAtMs >= kMaxDecodeAgeMs)
      continue;
    // 只交给界面当前显示的 XYZ。原始消息在本轮结束即释放。
    visible_.insert(topic, std::move(points));
    displayExpiresAt_.insert(topic, frame.receivedAtMs + kDisplayTimeoutMs);
    dirty_ = true;
  }
}

bool PerceptionCloudStream::poll(const PerceptionConfig& config,
                                 QHash<QString, QVector<Point3f>>* clouds)
{
  QMutexLocker lock(&mutex_);
  if (mode_ == Mode::Intrusion)
  {
    const auto boxes = enabledBoxes(config);
    if (boxes != boxes_)
    {
      boxes_ = boxes;
      invalidate();
    }
  }
  const qint64 now = clock_.elapsed();
  for (auto it = displayExpiresAt_.begin(); it != displayExpiresAt_.end();)
  {
    if (it.value() <= now)
    {
      visible_.remove(it.key());
      it = displayExpiresAt_.erase(it);
      dirty_ = true;
    }
    else ++it;
  }
  if (!dirty_) return false;
  *clouds = visible_;
  dirty_ = false;
  return true;
}

}  // namespace perception
}  // namespace ant_ui
