#ifndef FORKLIFT_NAV_DEPLOY_UI_REORDER_VISIBILITY_H
#define FORKLIFT_NAV_DEPLOY_UI_REORDER_VISIBILITY_H

namespace forklift_nav {

/**
 * @brief 站点属性对话框中「上移/下移」按钮的显示开关。
 *
 * 四个按钮（规则排序、动作排序）共用该开关，避免多处 hide() 分散维护。
 */
constexpr bool kShowStationReorderButtons = true;

}  // namespace forklift_nav

#endif  // FORKLIFT_NAV_DEPLOY_UI_REORDER_VISIBILITY_H
