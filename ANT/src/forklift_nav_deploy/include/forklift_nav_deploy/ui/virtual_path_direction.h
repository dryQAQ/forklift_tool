#ifndef FORKLIFT_NAV_DEPLOY_UI_VIRTUAL_PATH_DIRECTION_H
#define FORKLIFT_NAV_DEPLOY_UI_VIRTUAL_PATH_DIRECTION_H

namespace forklift_nav {

enum class VirtualPathDirection {
    ForwardOne,
    ReverseOne,
    Both
};

constexpr VirtualPathDirection kDefaultVirtualPathDirection = VirtualPathDirection::Both;

constexpr VirtualPathDirection nextVirtualPathDirection(VirtualPathDirection direction) {
    switch (direction) {
    case VirtualPathDirection::ForwardOne:
        return VirtualPathDirection::ReverseOne;
    case VirtualPathDirection::ReverseOne:
        return VirtualPathDirection::Both;
    case VirtualPathDirection::Both:
        return VirtualPathDirection::ForwardOne;
    }
    return kDefaultVirtualPathDirection;
}

constexpr bool isReverseVirtualPathDirection(VirtualPathDirection direction) {
    return direction == VirtualPathDirection::ReverseOne;
}

constexpr bool isBidirectionalVirtualPathDirection(VirtualPathDirection direction) {
    return direction == VirtualPathDirection::Both;
}

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_UI_VIRTUAL_PATH_DIRECTION_H
