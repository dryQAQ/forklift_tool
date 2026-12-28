/**
 * @file perception_local_store.h
 * @brief 离线训练套件仓库：本机目录或车体文件系统上的同名 JSON 文件。
 *
 * 默认实例只读写本机用户数据目录；通过 remote() 创建的车体仓库走现有
 * RemoteVehicleFs 文件协议，不调用运行配置的 save_suite/delete_suite 服务。
 */
#ifndef ANT_UI_PERCEPTION_PERCEPTION_LOCAL_STORE_H
#define ANT_UI_PERCEPTION_PERCEPTION_LOCAL_STORE_H

#include "ant_ui/perception/perception_types.h"

#include <QString>
#include <QVector>

namespace ant_ui
{
namespace view
{
class IRemoteFs;
}
namespace perception
{

class PerceptionLocalStore
{
public:
  explicit PerceptionLocalStore(const QString& root = QString());
  /** 车体训练套件仓库；root 为相对车体 fs_root 的目录。 */
  static PerceptionLocalStore remote(view::IRemoteFs* fs,
                                     const QString& root = QStringLiteral("perception-training"));

  static QString defaultRoot();
  QString root() const { return root_; }
  bool isRemote() const { return remote_; }

  bool list(QVector<SuiteInfo>* suites, QString* error) const;
  bool load(const QString& suiteId, PerceptionConfig* config, QString* error) const;
  bool save(PerceptionConfig config, QString* error);
  bool remove(const QString& suiteId, QString* error);

private:
  QString fileFor(const QString& suiteId, QString* error) const;

  QString root_;
  view::IRemoteFs* remoteFs_{nullptr};
  bool remote_{false};
};

}  // namespace perception
}  // namespace ant_ui

#endif  // ANT_UI_PERCEPTION_PERCEPTION_LOCAL_STORE_H
