#ifndef FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_WRITER_H
#define FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_WRITER_H

#include <QByteArray>
#include <QObject>
#include <QString>

#include <geometry_msgs/PoseStamped.h>
#include <ros/callback_queue.h>
#include <ros/node_handle.h>
#include <ros/subscriber.h>

class QTimer;

namespace forklift_nav {

/** NDT 初始定位文件中的 7 个位姿分量。 */
struct NdtInitPose {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  double qx = 0.0;
  double qy = 0.0;
  double qz = 0.0;
  double qw = 1.0;
};

/** 固定的 NDT 初始定位文件：~/work/workspace/param/ndt_init_pose.yaml。 */
QString ndtInitPosePath();

/** 生成标准单行流式 YAML（仅在目标文件不存在时使用）。 */
QByteArray formatNdtInitPoseYaml(const NdtInitPose& pose);

/** 按文件中的写法格式化单个数值（无损精度、不做数值变换）。 */
QString formatNdtInitPoseScalar(double value);

/**
 * 进程内最近一帧 /current_pose（由 NdtInitPoseWriter 持续更新），
 * 供任意界面预填“初始化位置”对话框。已收到位姿时返回 true。
 */
bool latestNdtInitPose(NdtInitPose* pose);

/** 读取并校验 position / orientation。文件缺失或格式错误时返回 false。 */
bool readNdtInitPoseFile(const QString& path, NdtInitPose* pose, QString* error);

/**
 * 只替换 position / orientation 的数值，其余键、顺序、注释与排版原样保留。
 * 数值按原样写入（不做归一化、不做精度截断）。根节点不是映射或无法解析时返回 false。
 */
bool updateNdtInitPoseYaml(const QByteArray& source, const NdtInitPose& pose, QByteArray* result,
                           QString* error);

/**
 * 必要时创建父目录，并以 QSaveFile 原子写入目标文件。
 * 文件已存在时只更新位姿数值，完整保留其他配置数据；无法安全合并时不写入。
 */
bool writeNdtInitPoseFile(const QString& path, const NdtInitPose& pose, QString* error);

/**
 * 订阅 /current_pose：启动后收到首帧自动写入一次 NDT 初始定位文件，
 * 并持续跟踪最新车辆位姿，供“初始化位置”对话框预填数值。
 */
class NdtInitPoseWriter : public QObject {
  Q_OBJECT

 public:
  explicit NdtInitPoseWriter(QObject* parent = nullptr);
  ~NdtInitPoseWriter() override;

  QString filePath() const { return filePath_; }

  /** 已收到过 /current_pose 时，把最近一帧位姿写入 pose 并返回 true。 */
  bool latestPose(NdtInitPose* pose) const;

 private:
  void processRosCallbacks();
  void onPose(const geometry_msgs::PoseStamped::ConstPtr& message);
  void writePose(const NdtInitPose& pose);

  QString filePath_;
  bool autoWritePending_ = false;
  bool hasLatestPose_ = false;
  NdtInitPose latestPose_;
  ros::NodeHandle nodeHandle_;
  ros::CallbackQueue callbackQueue_;
  ros::Subscriber subscriber_;
  QTimer* pollTimer_ = nullptr;
};

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_NDT_INIT_POSE_WRITER_H
