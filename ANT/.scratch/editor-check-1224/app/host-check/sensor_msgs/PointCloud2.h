#pragma once
#include <memory>
namespace sensor_msgs {
struct PointCloud2 { using Ptr = std::shared_ptr<PointCloud2>; };
using PointCloud2Ptr = PointCloud2::Ptr;
using PointCloud2ConstPtr = std::shared_ptr<const PointCloud2>;
}
