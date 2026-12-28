/**
 * @file point_cloud_floor_smoke.cpp
 * @brief 点云按楼层挑选/合并与坐标系匹配的冒烟测试（不依赖 GTest、不需要显示器）
 *
 * 覆盖 `view::selectPointCloudsForFloor()` / `mergePointClouds()` 的五类分支：
 *   1. 本层命中；
 *   2. 本层没有数据 → 回退到 kAllFloors 那一份；
 *   3. 完全没有数据 → 两个指针都是 nullptr；
 *   4. 空点云视同没有数据；
 *   5. 合并顺序（先 first 后 second）与总点数。
 *
 * 另覆盖坐标系匹配（“地图与点云不在同一点”的判定基础）：
 *   6. XY 包围盒；
 *   7. 两个包围盒的最近距离；
 *   8. 当前楼层 / 最近楼层 / 歧义 / 无站点 的分类。
 *
 * 另覆盖画布点云着色（设置 → 主题 → 点云）：
 *   9. 默认单色 #55aaff、单色、高度渐变、跟随画布四种解析；
 *   10. 模式字符串与落盘覆盖值的规范化。
 *
 * 用法：
 *   qmake point_cloud_floor_smoke.pro && mingw32-make
 *   release\point_cloud_floor_smoke.exe      # 退出码 0 = 通过
 */
#include <QMap>

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ant_ui/view/point_cloud.h"

namespace
{

int g_failures = 0;

void expect(bool condition, const char* what)
{
  if (condition)
  {
    std::printf("  PASS  %s\n", what);
    return;
  }
  ++g_failures;
  std::printf("  FAIL  %s\n", what);
}

ant_ui::view::PointCloud makeCloud(int count, float offset)
{
  ant_ui::view::PointCloud cloud;
  for (int i = 0; i < count; ++i)
  {
    cloud.points.push_back(
        ant_ui::view::Point3f{offset + static_cast<float>(i), offset, 0.0f, 0.0f});
  }
  return cloud;
}

}  // namespace

int main()
{
  using ant_ui::view::PointCloud;
  using ant_ui::view::selectPointCloudsForFloor;
  using ant_ui::view::mergePointClouds;
  using ant_ui::view::kPointCloudAllFloors;

  std::printf("== 1. 本层命中\n");
  {
    QMap<int, PointCloud> byFloor;
    byFloor.insert(1, makeCloud(2, 0.0f));
    byFloor.insert(2, makeCloud(3, 10.0f));
    const auto sel = selectPointCloudsForFloor(byFloor, nullptr, 1);
    expect(sel.imported != nullptr, "F1 有导入点云");
    expect(sel.imported != nullptr && sel.imported->size() == 2, "F1 取到本层那一份（2 点）");
    expect(sel.external == nullptr, "没有外部点云时 external 为空");

    const auto sel2 = selectPointCloudsForFloor(byFloor, nullptr, 2);
    expect(sel2.imported != nullptr && sel2.imported->size() == 3, "F2 取到本层那一份（3 点）");
  }

  std::printf("== 2. 本层没有 → 回退 kAllFloors\n");
  {
    QMap<int, PointCloud> byFloor;
    byFloor.insert(kPointCloudAllFloors, makeCloud(4, 0.0f));
    byFloor.insert(2, makeCloud(3, 10.0f));
    const auto sel = selectPointCloudsForFloor(byFloor, nullptr, 1);
    expect(sel.imported != nullptr && sel.imported->size() == 4,
           "F1 无数据时回退到“全部楼层”那一份（4 点）");

    const auto sel2 = selectPointCloudsForFloor(byFloor, nullptr, 2);
    expect(sel2.imported != nullptr && sel2.imported->size() == 3,
           "本层有数据时优先本层，不回退");
  }

  std::printf("== 3. 完全没有数据\n");
  {
    QMap<int, PointCloud> byFloor;
    const auto sel = selectPointCloudsForFloor(byFloor, nullptr, 3);
    expect(sel.imported == nullptr, "无导入点云时 imported 为空");
    expect(sel.external == nullptr, "无外部点云时 external 为空");
  }

  std::printf("== 4. 空点云视同没有数据\n");
  {
    QMap<int, PointCloud> byFloor;
    byFloor.insert(1, PointCloud{});
    PointCloud emptyExternal;
    const auto sel = selectPointCloudsForFloor(byFloor, &emptyExternal, 1);
    expect(sel.imported == nullptr, "本层存的是空点云 → 不选中");
    expect(sel.external == nullptr, "外部点云为空 → 不选中");
  }

  std::printf("== 5. 外部点云不分楼层\n");
  {
    QMap<int, PointCloud> byFloor;
    PointCloud external = makeCloud(5, 100.0f);
    for (int floor : {1, 2, 7})
    {
      const auto sel = selectPointCloudsForFloor(byFloor, &external, floor);
      expect(sel.external != nullptr && sel.external->size() == 5, "外部点云在任何楼层都可见");
    }
  }

  std::printf("== 6. 合并顺序与总点数\n");
  {
    const PointCloud first = makeCloud(2, 0.0f);
    const PointCloud second = makeCloud(3, 100.0f);
    const PointCloud merged = mergePointClouds(first, second);
    expect(merged.size() == 5, "合并后总点数为两份之和");
    expect(!merged.points.empty() && merged.points.front().x == first.points.front().x,
           "first 的点排在前面");
    expect(merged.points.size() == 5 && merged.points.back().x == second.points.back().x,
           "second 的点排在后面");
  }

  std::printf("== 7. “同时”模式：同一楼层两份都可见\n");
  {
    QMap<int, PointCloud> byFloor;
    byFloor.insert(1, makeCloud(2, 0.0f));
    PointCloud external = makeCloud(3, 50.0f);
    const auto sel = selectPointCloudsForFloor(byFloor, &external, 1);
    expect(sel.imported != nullptr && sel.external != nullptr, "导入与外部同时可选");
    const PointCloud merged = mergePointClouds(*sel.external, *sel.imported);
    expect(merged.size() == 5, "叠加显示时总点数 = 外部 + 导入");
  }

  std::printf("== 8. XY 包围盒\n");
  {
    PointCloud cloud;
    cloud.points.push_back(ant_ui::view::Point3f{1.0f, -2.0f, 9.0f, 0.0f});
    cloud.points.push_back(ant_ui::view::Point3f{-3.0f, 4.0f, -1.0f, 0.0f});
    cloud.points.push_back(ant_ui::view::Point3f{2.0f, 0.0f, 0.0f, 0.0f});
    const auto bounds = ant_ui::view::pointCloudXyBounds(cloud);
    expect(bounds.valid, "非空点云有包围盒");
    expect(bounds.minX == -3.0 && bounds.maxX == 2.0 && bounds.minY == -2.0 &&
               bounds.maxY == 4.0,
           "包围盒取 XY 的 min/max（z 不参与）");

    const auto empty = ant_ui::view::pointCloudXyBounds(PointCloud{});
    expect(!empty.valid, "空点云包围盒无效");
  }

  std::printf("== 9. 包围盒最近距离\n");
  {
    using ant_ui::view::XyBounds;
    XyBounds a{true, 0.0, 0.0, 10.0, 10.0};
    XyBounds b{true, 4.0, 4.0, 6.0, 6.0};
    expect(ant_ui::view::xyGapMeters(a, b) == 0.0, "包含关系距离为 0");

    XyBounds c{true, 13.0, 14.0, 20.0, 20.0};
    const double gap = ant_ui::view::xyGapMeters(a, c);
    expect(std::abs(gap - 5.0) < 1e-9, "分离矩形取斜向欧氏距离（3-4-5）");

    XyBounds invalid;
    expect(std::isinf(ant_ui::view::xyGapMeters(a, invalid)), "无效包围盒距离为正无穷");
  }

  std::printf("== 10. 楼层坐标系匹配\n");
  {
    using ant_ui::view::FloorFrameMatch;
    using ant_ui::view::XyBounds;
    // 现场数据形状：F1 在 y≈0、F-1 在 y≈+300、F10 在 y≈-197，点云在 F1 附近。
    QMap<int, XyBounds> floors;
    floors.insert(1, XyBounds{true, 22.0, -15.0, 36.0, 0.0});
    floors.insert(-1, XyBounds{true, -6.0, 292.0, 1.5, 303.0});
    floors.insert(10, XyBounds{true, 0.3, -199.3, 5.5, -196.7});
    const XyBounds cloud{true, -10.4, -35.5, 23.3, 24.6};

    const FloorFrameMatch onF1 = ant_ui::view::matchPointCloudFloor(cloud, floors, 1, 5.0);
    expect(onF1.hasCloud, "点云有效");
    expect(onF1.hasCurrentFloor && onF1.sameAsCurrent, "F1：点云与本层地图同帧");
    expect(!onF1.bestIsOther, "同帧时不建议其他楼层");
    expect(onF1.matchingFloors == QList<int>{1}, "同帧只列出 F1");

    const FloorFrameMatch onF10 = ant_ui::view::matchPointCloudFloor(cloud, floors, 10, 5.0);
    expect(onF10.hasCurrentFloor && !onF10.sameAsCurrent, "F10：点云与本层地图不同帧");
    expect(onF10.bestFloorNumber == 1 && onF10.bestIsOther, "置信建议：更像 F1");
    expect(onF10.currentGapMeters > 100.0, "F10 与本层相距超过 100 m");

    const XyBounds far{true, 100.0, 100.0, 110.0, 110.0};
    const FloorFrameMatch unmatched = ant_ui::view::matchPointCloudFloor(far, floors, 10, 5.0);
    expect(!unmatched.sameAsCurrent && !unmatched.bestIsOther,
           "都超出容差：不给建议，只报距离");

    QMap<int, XyBounds> noFloor10 = floors;
    noFloor10.remove(10);
    const FloorFrameMatch noCurrent =
        ant_ui::view::matchPointCloudFloor(cloud, noFloor10, 10, 5.0);
    expect(!noCurrent.hasCurrentFloor, "本层无站点：hasCurrentFloor=false");
    expect(noCurrent.bestFloorNumber == 1, "本层无站点仍能报最近楼层");

    // 两层都与点云相交 → 不把任何一层当成唯一结论。
    QMap<int, XyBounds> ambiguous;
    ambiguous.insert(1, XyBounds{true, 0.0, 0.0, 10.0, 10.0});
    ambiguous.insert(2, XyBounds{true, 5.0, 5.0, 15.0, 15.0});
    const FloorFrameMatch both = ant_ui::view::matchPointCloudFloor(
        XyBounds{true, 4.0, 4.0, 6.0, 6.0}, ambiguous, 2, 5.0);
    expect(both.matchingFloors.size() == 2, "歧义时列出所有匹配楼层");
    expect(both.sameAsCurrent, "当前楼层在匹配集合内即视为同帧");
  }

  std::printf("== 11. 点云显示变换（平移 + 旋转，仅显示）\n");
  {
    using ant_ui::view::PointCloud;
    using ant_ui::view::PointCloudDisplayTransform;
    using ant_ui::view::XyBounds;

    // 原始矩形：x 0..10、y 0..4；中心 (5,2)。
    PointCloud cloud;
    cloud.points.push_back(ant_ui::view::Point3f{0.0f, 0.0f, 1.5f, 7.0f});
    cloud.points.push_back(ant_ui::view::Point3f{10.0f, 0.0f, 2.5f, 8.0f});
    cloud.points.push_back(ant_ui::view::Point3f{10.0f, 4.0f, 3.5f, 9.0f});
    cloud.points.push_back(ant_ui::view::Point3f{0.0f, 4.0f, 4.5f, 10.0f});

    const auto translated = ant_ui::view::applyPointCloudDisplayTransform(
        cloud, PointCloudDisplayTransform{true, 100.0, -50.0, 0.0, 0.0});
    const auto translatedBounds = ant_ui::view::pointCloudXyBounds(translated);
    expect(translatedBounds.minX == 100.0 && translatedBounds.maxX == 110.0 &&
               translatedBounds.minY == -50.0 && translatedBounds.maxY == -46.0,
           "平移只改 x/y");
    expect(translated.points.front().z == 1.5f && translated.points.front().intensity == 7.0f,
           "平移保留 z 与 intensity");

    // 与 map_transforms.yaml 同语义：绕坐标原点旋转 90°。
    // 原矩形 (0..10, 0..4) → x 由 -y 得到 [-4,0]、y 由 x 得到 [0,10]。
    const auto rotated = ant_ui::view::applyPointCloudDisplayTransform(
        cloud, PointCloudDisplayTransform{true, 0.0, 0.0, 0.0, 1.5707963267948966});
    const auto rotatedBounds = ant_ui::view::pointCloudXyBounds(rotated);
    expect(std::abs(rotatedBounds.minX + 4.0) < 1e-4 &&
               std::abs(rotatedBounds.maxX - 0.0) < 1e-4,
           "绕原点旋转 90° 后 x 方向");
    expect(std::abs(rotatedBounds.minY - 0.0) < 1e-4 &&
               std::abs(rotatedBounds.maxY - 10.0) < 1e-4,
           "绕原点旋转 90° 后 y 方向");

    const auto lifted = ant_ui::view::applyPointCloudDisplayTransform(
        cloud, PointCloudDisplayTransform{true, 0.0, 0.0, 1.25, 0.0});
    expect(std::abs(lifted.points.front().z - 2.75f) < 1e-6f, "dz 会作用到 z（高度着色）");

    const auto identity = ant_ui::view::applyPointCloudDisplayTransform(
        cloud, PointCloudDisplayTransform{});
    expect(identity.size() == cloud.size() &&
               identity.points.back().x == cloud.points.back().x &&
               identity.points.back().y == cloud.points.back().y,
           "未启用变换返回原样副本");

    const auto aligned = ant_ui::view::alignPointCloudToBounds(
        XyBounds{true, 0.0, 0.0, 10.0, 4.0}, XyBounds{true, 90.0, 190.0, 110.0, 196.0});
    expect(aligned.enabled && aligned.dx == 95.0 && aligned.dy == 191.0 &&
               aligned.yawRad == 0.0,
           "按包围盒中心对齐（仅平移）");
    // 先绕原点转 90° 再平移让中心对齐：旋转后的中心是 (-2, 5)，目标中心 (100,193)。
    const auto alignedRotated = ant_ui::view::alignPointCloudToBounds(
        XyBounds{true, 0.0, 0.0, 10.0, 4.0}, XyBounds{true, 90.0, 190.0, 110.0, 196.0},
        1.5707963267948966);
    expect(alignedRotated.enabled && std::abs(alignedRotated.dx - 102.0) < 1e-9 &&
               std::abs(alignedRotated.dy - 188.0) < 1e-9 &&
               std::abs(alignedRotated.yawRad - 1.5707963267948966) < 1e-12,
           "旋转后对齐中心");
    expect(!ant_ui::view::alignPointCloudToBounds(XyBounds{}, XyBounds{true, 0, 0, 1, 1}).enabled,
           "无效包围盒不产生变换");
  }

  std::printf("== 12. 画布点云着色（默认单色 #55aaff / 渐变 / 跟随画布）\n");
  {
    using ant_ui::view::PointCloudColorMode;
    using ant_ui::view::defaultPointCloudColor;
    using ant_ui::view::makePointCloudColorOverrides;
    using ant_ui::view::pointCloudColorModeFromKey;
    using ant_ui::view::pointCloudColorModeKey;
    using ant_ui::view::resolvePointCloudDisplayColors;

    const QColor dark(QStringLiteral("#2b2f33"));
    const QColor light(QStringLiteral("#a9a9a9"));
    const QColor defaultPoint = defaultPointCloudColor();
    const QColor red(QStringLiteral("#ff0000"));
    const QColor green(QStringLiteral("#00ff00"));
    const QColor blue(QStringLiteral("#0000ff"));

    // 默认（无覆盖 / 未知模式）→ 单色 #55aaff。
    const auto defaultColors = resolvePointCloudDisplayColors(
        dark, pointCloudColorModeFromKey(QString()), QColor(), QColor(), QColor());
    expect(defaultColors.low == defaultPoint && defaultColors.high == defaultPoint &&
               defaultColors.image == defaultPoint,
           "默认模式为单色 #55aaff");
    expect(pointCloudColorModeFromKey(QStringLiteral(" SINGLE ")) ==
               PointCloudColorMode::Single,
           "模式解析忽略大小写/空白");
    expect(pointCloudColorModeFromKey(QStringLiteral("bogus")) == PointCloudColorMode::Single,
           "未知模式回退 Single");
    expect(pointCloudColorModeKey(PointCloudColorMode::Single) == QStringLiteral("single") &&
               pointCloudColorModeKey(PointCloudColorMode::Gradient) ==
                   QStringLiteral("gradient") &&
               pointCloudColorModeKey(PointCloudColorMode::Auto) == QStringLiteral("auto"),
           "模式键往返");

    const auto singleColors = resolvePointCloudDisplayColors(
        dark, PointCloudColorMode::Single, red, QColor(), QColor());
    expect(singleColors.low == red && singleColors.high == red && singleColors.image == red,
           "单色模式三色一致");

    const auto gradientColors = resolvePointCloudDisplayColors(
        light, PointCloudColorMode::Gradient, QColor(), green, blue);
    expect(gradientColors.low == green && gradientColors.high == blue &&
               gradientColors.image == blue,
           "高度渐变使用低/高两色，栅格图用高处色");
    const auto halfGradient = resolvePointCloudDisplayColors(
        light, PointCloudColorMode::Gradient, QColor(), green, QColor());
    expect(halfGradient.low == defaultPoint && halfGradient.high == defaultPoint &&
               halfGradient.image == defaultPoint,
           "渐变缺高处色时整体回退默认单色 #55aaff");

    const auto darkAuto = resolvePointCloudDisplayColors(
        dark, PointCloudColorMode::Auto, QColor(), QColor(), QColor());
    expect(darkAuto.low == QColor(74, 127, 224) && darkAuto.high == QColor(255, 210, 77) &&
               darkAuto.image == darkAuto.high,
           "深底自动对比色");
    const auto lightAuto = resolvePointCloudDisplayColors(
        light, PointCloudColorMode::Auto, QColor(), QColor(), QColor());
    expect(lightAuto.low == QColor(31, 79, 184) && lightAuto.high == QColor(209, 84, 26) &&
               lightAuto.image == lightAuto.high,
           "浅底自动对比色");

    const auto overrideAuto =
        makePointCloudColorOverrides(QStringLiteral("auto"), red, green, blue);
    expect(overrideAuto.mode == QStringLiteral("auto") && overrideAuto.single.isEmpty() &&
               overrideAuto.low.isEmpty() && overrideAuto.high.isEmpty(),
           "auto 覆盖不写颜色");
    const auto overrideGradient =
        makePointCloudColorOverrides(QStringLiteral("gradient"), red, green, blue);
    expect(overrideGradient.mode == QStringLiteral("gradient") &&
               overrideGradient.low == QStringLiteral("#00ff00") &&
               overrideGradient.high == QStringLiteral("#0000ff") &&
               overrideGradient.single.isEmpty(),
           "gradient 只写两色");
    const auto overrideGradientInvalid =
        makePointCloudColorOverrides(QStringLiteral("gradient"), red, green, QColor());
    expect(overrideGradientInvalid.mode == QStringLiteral("single") &&
               overrideGradientInvalid.single == QStringLiteral("#55aaff"),
           "渐变缺色回退默认单色 #55aaff");
    const auto overrideSingle =
        makePointCloudColorOverrides(QStringLiteral("single"), red, green, blue);
    expect(overrideSingle.mode == QStringLiteral("single") &&
               overrideSingle.single == QStringLiteral("#ff0000") &&
               overrideSingle.low.isEmpty() && overrideSingle.high.isEmpty(),
           "single 只写单色");
    const auto overrideDefault =
        makePointCloudColorOverrides(QString(), QColor(), QColor(), QColor());
    expect(overrideDefault.mode == QStringLiteral("single") &&
               overrideDefault.single == QStringLiteral("#55aaff"),
           "缺省输入规范化为单色 #55aaff");
  }

  std::printf("\n%s（失败 %d 项）\n", g_failures == 0 ? "全部通过" : "存在失败", g_failures);
  return g_failures == 0 ? 0 : 1;
}
