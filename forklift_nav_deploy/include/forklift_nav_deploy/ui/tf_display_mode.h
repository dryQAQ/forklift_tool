#ifndef FORKLIFT_NAV_DEPLOY_TF_DISPLAY_MODE_H
#define FORKLIFT_NAV_DEPLOY_TF_DISPLAY_MODE_H

#include <string>

namespace forklift_nav {

enum class TfDisplayMode {
    FullTree,
    BaseLinkOnly
};

inline bool tfDisplayRequiresContinuousRendering(TfDisplayMode mode) {
    return mode == TfDisplayMode::BaseLinkOnly;
}

inline bool tfFrameVisible(TfDisplayMode mode, const std::string& frame) {
    return mode == TfDisplayMode::FullTree || frame == "base_link";
}

}  // namespace forklift_nav

#endif
