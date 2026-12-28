/**
 * @file vehicle_model_selector.h
 * @brief 楼层选择旁的车体模型选择器：选择本地三维模型文件供 RViz 显示。
 */
#ifndef FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_SELECTOR_H
#define FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_SELECTOR_H

#include <QColor>
#include <QComboBox>
#include <QMetaType>
#include <QPointer>
#include <QString>

class QDialog;

namespace forklift_nav {

/** 车体显示模型的手动调整量；模型只是显示物，不改变 base_link 或地图数据。 */
struct VehicleModelTransform {
  double offsetX{0.0};   ///< 相对默认居中位置的平移，米
  double offsetY{0.0};
  double offsetZ{0.0};
  double roll{0.0};      ///< 额外旋转，度
  double pitch{0.0};
  double yaw{0.0};
  double scale{1.0};     ///< 界面输入的统一缩放倍数 x，内部按 x*0.001 应用于网格数据
  QColor color{255, 0, 0};  ///< 显示颜色，默认红色；背面与空白区域同样使用该颜色
  double baseLinkScale{1.0};  ///< base_link 坐标轴显示大小倍率；1.0 = 默认
};

/**
 * @brief 车体模型文件下拉框
 *
 * 条目包含“不显示”、最近使用的模型文件和“导入模型…”。
 * 选择本地文件后通过 modelFileChanged 通知 RViz 显示；选择结果与最近列表保存在 QSettings。
 */
class VehicleModelSelector : public QComboBox {
  Q_OBJECT
public:
  explicit VehicleModelSelector(QWidget* parent = nullptr);

  /** @brief 当前选中的模型文件；未选择时为空字符串 */
  QString currentModelFile() const;

  /** @brief 重新读取 QSettings 中保存的模型选择（用于其他页面修改后同步） */
  void reloadFromSettings();

  /** @brief 当前手动调整量 */
  VehicleModelTransform modelTransform() const;

  /**
   * @brief 打开“调整模型位置”对话框（非模态）。
   *
   * 窗体自身可拖动：按住标题处或对话框空白区域即可移动，方便对照画布调整。
   */
  void openAdjustDialog();

  /**
   * @brief 项目内的模型目录（功能包 models/）。
   *
   * 放在这里的模型会被下拉框自动列出，直接替换/新增文件即可生效，
   * 与“导入模型…”选择的外部文件互不影响。
   */
  static QString modelDirectory();

  /**
   * @brief 默认车体模型：生产环境 GlobalParam.yaml 的 id 对应 STL。
   *
   * 解析不到时返回空字符串（不显示模型）。models/ 内的内置模型仍可在下拉框中手动选择。
   */
  static QString defaultModelFile();

  /**
   * @brief 应用启动时的默认模型（进程内调用一次）。
   *
   * 读取 ~vehicle_model_file / ~vehicle_model_config（未设置时使用
   * ~/work/PARAM/GlobalParam.yaml），把解析结果写入 QSettings，
   * 使本次启动忽略上次保存的手动选择。
   */
  static void applyStartupModelDefault();

signals:
  /** @brief 模型文件变化；空字符串表示不显示模型 */
  void modelFileChanged(const QString& path);
  /** @brief 模型位置/旋转/缩放调整变化 */
  void modelTransformChanged(const forklift_nav::VehicleModelTransform& transform);

private:
  void rebuildItems(const QString& selected);
  static QStringList bundledModels();
  void openModelFile();
  void rememberModel(const QString& path);

  bool rebuilding_{false};
  QString previousFile_;
  QPointer<QDialog> adjustDialog_;
};

}  // namespace forklift_nav

Q_DECLARE_METATYPE(forklift_nav::VehicleModelTransform)

#endif  // FORKLIFT_NAV_DEPLOY_VEHICLE_MODEL_SELECTOR_H
