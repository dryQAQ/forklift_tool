#pragma once
#include <algorithm>
#include <cmath>
#include <OgreCamera.h>
#include <OgreRoot.h>
#include <OgreRenderSystem.h>
#include <OgreRenderWindow.h>
#include <OgreRenderTargetListener.h>
#include <OgreRenderQueueListener.h>
#include <OgreViewport.h>
#include <rviz/view_controller.h>
#include <rviz/view_manager.h>
#include <rviz/properties/property.h>
namespace forklift_perception_console {
// 所有显示共享世界坐标裁剪；相机允许自由平移。 / Shared world clipping with unrestricted camera panning.
class DisplayBounds : public Ogre::RenderTargetListener, public Ogre::RenderQueueListener {
 public:
  explicit DisplayBounds(rviz::ViewManager* views) : views_(views) {}
  // Full calibration temporarily releases clipping and camera limits. / 全量标定临时解除裁剪和相机限制。
  void setRestricted(bool restricted) {
    restricted_ = restricted;
    if (restricted) initialized_ = true;  // Preserve the restored camera. / 保留恢复的相机。
  }
  bool restricted() const { return restricted_; }
  // 保留缩放边界并使用窗口尺寸计算正交比例。 / Preserve zoom bounds and use viewport dimensions.
  void preViewportUpdate(const Ogre::RenderTargetViewportEvent& event) override {
    if (!restricted_) return;
    auto* view = views_->getCurrent();
    if (!view || !view->getCamera()) return;
    auto* camera = view->getCamera();
    const double width = event.source->getActualWidth();
    const double height = event.source->getActualHeight();
    if (width <= 0 || height <= 0) return;
    auto* scale = view->getClassId() == "rviz/TopDownOrtho" ? view->subProp("Scale") : nullptr;
    if (scale && scale->getValue().isValid()) {
      const double minimum = std::min(width, height) / 10.0;
      const double value = scale->getValue().toDouble();
      const double adjusted = !initialized_ ? minimum : std::max(minimum, std::min(value, minimum * 20.0));
      if (adjusted != value) scale->setValue(adjusted);
      // Keep the zoom limits, but leave the camera center unrestricted so the
      // RViz view can be panned freely. The render clip planes below still
      // limit visible world content to base_link x/y in [-5 m, 5 m].
      initialized_ = true;
    } else {
      // 三维视图保留自由旋转和平移，只限制观察距离。 / Preserve 3D rotation and panning; limit distance only.
      auto* distance = view->subProp("Distance");
      if (distance && distance->getValue().isValid()) {
        const double value = distance->getValue().toDouble();
        const double maximum = 5.0 / std::tan(camera->getFOVy().valueRadians() / 2.0);
        distance->setValue(std::max(0.1, std::min(value, maximum)));
      }
      // Do not clamp the 3D focal point: mouse panning must remain free.
      // The render clip planes below preserve the existing display boundary.
    }
  }
  // 场景建立投影时可能清除裁剪，故在每个绘制队列前重新应用。 / Reapply after scene setup.
  void renderQueueStarted(Ogre::uint8, const Ogre::String&, bool&) override {
    if (!restricted_) {
      Ogre::Root::getSingleton().getRenderSystem()->resetClipPlanes();
      return;
    }
    Ogre::PlaneList planes;
    planes.emplace_back(Ogre::Vector3::UNIT_X, -5.0f);
    planes.emplace_back(Ogre::Vector3::NEGATIVE_UNIT_X, -5.0f);
    planes.emplace_back(Ogre::Vector3::UNIT_Y, -5.0f);
    planes.emplace_back(Ogre::Vector3::NEGATIVE_UNIT_Y, -5.0f);
    Ogre::Root::getSingleton().getRenderSystem()->setClipPlanes(planes);
  }
  // 避免影响进程内其他渲染窗口。 / Restore clipping after this viewport.
  void postViewportUpdate(const Ogre::RenderTargetViewportEvent&) override {
    Ogre::Root::getSingleton().getRenderSystem()->resetClipPlanes();
  }
  void reset() { initialized_ = false; }
 private:
  rviz::ViewManager* views_;
  bool initialized_{false};
  bool restricted_{true};
};
}
