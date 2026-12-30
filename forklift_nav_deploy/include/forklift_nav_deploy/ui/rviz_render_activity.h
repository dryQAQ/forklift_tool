#ifndef FORKLIFT_NAV_DEPLOY_RVIZ_RENDER_ACTIVITY_H
#define FORKLIFT_NAV_DEPLOY_RVIZ_RENDER_ACTIVITY_H

namespace forklift_nav {

enum class RvizRenderMode {
    Adaptive,
    Continuous
};

class RvizRenderActivityState {
public:
    explicit RvizRenderActivityState(
            RvizRenderMode mode = RvizRenderMode::Adaptive)
        : mode_(mode) {}

    void setMode(RvizRenderMode mode) { mode_ = mode; }
    void setVisible(bool visible) {
        visible_ = visible;
        if (!visible_) awake_ = false;
    }
    void setContinuousActivity(bool active) { continuousActivity_ = active; }
    void wake() { awake_ = true; }
    void idle() {
        if (!continuousActivity_) awake_ = false;
    }

    bool isAdaptive() const { return mode_ == RvizRenderMode::Adaptive; }
    bool hasContinuousActivity() const { return continuousActivity_; }
    bool shouldRender() const {
        return visible_ &&
            (mode_ == RvizRenderMode::Continuous || continuousActivity_ || awake_);
    }

private:
    RvizRenderMode mode_ = RvizRenderMode::Adaptive;
    bool visible_ = true;
    bool continuousActivity_ = false;
    bool awake_ = true;
};

}  // namespace forklift_nav

#endif
