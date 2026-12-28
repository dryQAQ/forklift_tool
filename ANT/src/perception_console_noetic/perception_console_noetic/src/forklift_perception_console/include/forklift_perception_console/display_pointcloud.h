#pragma once

#include <sensor_msgs/PointCloud2.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl_conversions/pcl_conversions.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

namespace forklift_perception_console {

// 每格保留真实输入点，保护点优先；返回显示点，不合成跨区域质心。
// Sample actual points per voxel; protected region representatives take priority.
inline bool samplePointCloudForDisplay(
    const pcl::PointCloud<pcl::PointXYZ>& source, double leaf_size,
    std::size_t max_points, const std::set<std::size_t>& protected_indices,
    pcl::PointCloud<pcl::PointXYZ>* output, std::string* error) {
  if (!output || !error) return false;
  output->clear();
  if (!std::isfinite(leaf_size) || leaf_size <= 0.0) {
    *error = "DISPLAY_VOXEL_LEAF_INVALID";
    return false;
  }
  using Key = std::array<long double, 3>;
  struct Hash {
    std::size_t operator()(const Key& key) const {
      std::size_t value = 0;
      for (const auto coordinate : key)
        value ^= std::hash<long double>{}(coordinate) + 0x9e3779b9U +
            (value << 6U) + (value >> 2U);
      return value;
    }
  };
  const auto finite = [](const pcl::PointXYZ& point) {
    return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
  };
  const auto key = [leaf_size](const pcl::PointXYZ& point) {
    // long double 避免极小合法叶尺寸导致网格索引溢出。 / Avoid overflow for tiny valid leaves.
    return Key{{std::floor(static_cast<long double>(point.x) / leaf_size),
                std::floor(static_cast<long double>(point.y) / leaf_size),
                std::floor(static_cast<long double>(point.z) / leaf_size)}};
  };
  try {
    std::unordered_set<Key, Hash> occupied;
    std::set<std::size_t> selected;
    for (const auto index : protected_indices) {
      if (index < source.size() && finite(source[index])) {
        selected.insert(index);
        occupied.insert(key(source[index]));
      }
    }
    std::vector<std::size_t> candidates;
    for (std::size_t index = 0; index < source.size(); ++index) {
      if (finite(source[index]) && occupied.insert(key(source[index])).second)
        candidates.push_back(index);
    }
    const std::size_t budget = max_points == 0U
        ? selected.size() + candidates.size() : std::max(max_points, selected.size());
    const std::size_t remaining = std::min(candidates.size(), budget - selected.size());
    for (std::size_t index = 0; index < remaining; ++index)
      selected.insert(candidates[index * candidates.size() / remaining]);
    output->reserve(selected.size());
    for (const auto index : selected) output->push_back(source[index]);
    output->is_dense = true;
    error->clear();
    return true;
  } catch (const std::exception& exception) {
    output->clear();
    *error = exception.what();
    return false;
  }
}

// 校验并解码标准 XYZ 云；空输入产生合法空点集。 / Validate and decode XYZ, including empty input.
inline bool decodePointCloudForDisplay(
    const sensor_msgs::PointCloud2& input,
    pcl::PointCloud<pcl::PointXYZ>* output, std::string* error) {
  if (!output || !error) return false;
  output->clear();
  if (input.width == 0U || input.height == 0U) {
    error->clear();
    return true;
  }
  const sensor_msgs::PointField* xyz[3] = {nullptr, nullptr, nullptr};
  for (const auto& field : input.fields) {
    if (field.name == "x") xyz[0] = &field;
    if (field.name == "y") xyz[1] = &field;
    if (field.name == "z") xyz[2] = &field;
  }
  for (const auto* field : xyz) {
    if (!field || field->datatype != sensor_msgs::PointField::FLOAT32 ||
        field->count == 0U || static_cast<std::uint64_t>(field->offset) + sizeof(float) > input.point_step) {
      *error = "DISPLAY_POINTCLOUD_FIELDS_INVALID";
      return false;
    }
  }
  if (input.is_bigendian || input.point_step == 0U ||
      input.row_step < static_cast<std::uint64_t>(input.width) * input.point_step ||
      input.data.size() < static_cast<std::uint64_t>(input.height) * input.row_step) {
    *error = "DISPLAY_POINTCLOUD_LAYOUT_INVALID";
    return false;
  }
  try {
    pcl::fromROSMsg(input, *output);
    error->clear();
    return true;
  } catch (const std::exception& exception) {
    *error = exception.what();
    return false;
  }
}

// 与侵入显示复用叶尺寸/真实点采样，允许全量显示保留 ±5m 外的点。
// Share sampling with intrusion previews without applying their spatial regions.
inline bool downsamplePointCloudForDisplay(
    const sensor_msgs::PointCloud2& input, double leaf_size,
    pcl::PointCloud<pcl::PointXYZ>* output, std::string* error,
    std::size_t max_points = 0U) {
  if (!output || !error) return false;
  output->clear();
  pcl::PointCloud<pcl::PointXYZ> source;
  return decodePointCloudForDisplay(input, &source, error) &&
      samplePointCloudForDisplay(source, leaf_size, max_points, {}, output, error);
}

// 输出保持输入时间/坐标系；错误也清除已有结果，调用方可发布合法空云。
// Preserve header and clear previous output even on failure.
inline bool downsamplePointCloudForDisplay(
    const sensor_msgs::PointCloud2& input, double leaf_size,
    sensor_msgs::PointCloud2* output, std::string* error,
    std::size_t max_points = 0U) {
  if (!output || !error) return false;
  pcl::PointCloud<pcl::PointXYZ> sampled;
  const bool valid = downsamplePointCloudForDisplay(input, leaf_size, &sampled, error, max_points);
  pcl::toROSMsg(sampled, *output);
  output->header = input.header;
  output->height = 1U;
  return valid;
}

}  // namespace forklift_perception_console
